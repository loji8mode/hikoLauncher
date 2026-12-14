/**
 * Autoplay-compliant audio manager with Master / Music / SFX volume controls, mute,
 * tab-visibility auto-pause, and owner drop-in local asset slots.
 *
 * Asset policy (19_CONTEST_AND_ASSETS.md):
 * No AI-generated music/SFX or unlicensed Minecraft audio is bundled.
 * Players or the owner can load cleared human-created OGG/MP3/WAV files into
 * the Music or SFX slots at runtime, or place cleared assets in `web/assets/audio/`.
 */

export class AudioController {
  constructor(initialSettings) {
    this.settings = { ...initialSettings };
    this.userInteracted = false;
    this.musicEl = null;
    this.musicTrackName = null;
    this.sfxUrls = {};
    this.playing = false;

    const unlock = () => {
      this.userInteracted = true;
      if (this.musicEl && this.playing && !this.settings.muted && !document.hidden) {
        this.musicEl.play().catch(() => {});
      }
      window.removeEventListener('pointerdown', unlock);
      window.removeEventListener('keydown', unlock);
    };
    window.addEventListener('pointerdown', unlock, { passive: true });
    window.addEventListener('keydown', unlock, { passive: true });

    document.addEventListener('visibilitychange', () => {
      if (!this.musicEl) return;
      if (document.hidden && this.settings.pauseAudioOnHide) {
        this.musicEl.pause();
      } else if (!document.hidden && this.playing && this.userInteracted && !this.settings.muted) {
        this.musicEl.play().catch(() => {});
      }
    });
  }

  applySettings(settings) {
    this.settings = { ...this.settings, ...settings };
    this._syncVolumes();
  }

  _effectiveMusicGain() {
    if (this.settings.muted) return 0;
    return ((this.settings.masterVolume ?? 75) / 100) * ((this.settings.musicVolume ?? 55) / 100);
  }

  _effectiveSfxGain() {
    if (this.settings.muted) return 0;
    return ((this.settings.masterVolume ?? 75) / 100) * ((this.settings.sfxVolume ?? 80) / 100);
  }

  _syncVolumes() {
    if (!this.musicEl) return;
    this.musicEl.volume = Math.max(0, Math.min(1, this._effectiveMusicGain()));
    if (this.settings.muted) {
      this.musicEl.pause();
    } else if (this.playing && this.userInteracted && !document.hidden) {
      this.musicEl.play().catch(() => {});
    }
  }

  loadLocalMusicFile(file) {
    if (!file) return;
    if (this.musicEl) {
      this.musicEl.pause();
      if (this.musicEl.src.startsWith('blob:')) URL.revokeObjectURL(this.musicEl.src);
    }
    const url = URL.createObjectURL(file);
    this.musicEl = new Audio(url);
    this.musicEl.loop = true;
    this.musicTrackName = file.name;
    this.playing = true;
    this._syncVolumes();
    if (this.userInteracted && !this.settings.muted) {
      this.musicEl.play().catch(() => {});
    }
  }

  loadLocalSfxFile(slotName, file) {
    if (!file) return;
    if (this.sfxUrls[slotName]) URL.revokeObjectURL(this.sfxUrls[slotName]);
    this.sfxUrls[slotName] = URL.createObjectURL(file);
  }

  playSfx(slotName = 'click') {
    if (!this.userInteracted || this.settings.muted) return;
    const url = this.sfxUrls[slotName];
    if (!url) return; // No unlicensed or AI-synthesized fallback
    const gain = this._effectiveSfxGain();
    if (gain <= 0) return;
    const el = new Audio(url);
    el.volume = Math.max(0, Math.min(1, gain));
    el.play().catch(() => {});
  }

  toggleMusicPlayback() {
    if (!this.musicEl) return false;
    this.playing = !this.playing;
    if (this.playing && this.userInteracted && !this.settings.muted) {
      this.musicEl.play().catch(() => {});
    } else {
      this.musicEl.pause();
    }
    return this.playing;
  }

  getStatus() {
    return {
      hasMusicTrack: Boolean(this.musicEl),
      musicTrackName: this.musicTrackName,
      playing: this.playing,
      loadedSfxSlots: Object.keys(this.sfxUrls)
    };
  }
}
