/**
 * Interactive Visual Infrastructure Stage Renderer (v0.3.1 — Crisp Pixel-Art Scene).
 *
 * - Polished room / window / desk / live TPS monitor / router / PC / server-rack / datacenter / quantum visuals.
 * - Preserves all 7 infrastructure progression stages with natural visual evolution.
 * - Physical hosts are visually distinguishable and clickable/selectable WITHOUT ugly "#1" text labels underneath.
 * - Stage indicator moved out of the canvas into a crisp integrated HTML header bar.
 * - Weekly floating deltas moved out of canvas text into sleek animated DOM floating pills after the report closes.
 */

import { getInfrastructureStage, REQUIRED_PART_IDS, MAX_PART_TIER } from '../shared/config.js';
import { isHostMaxed } from '../shared/state.js';

export class InfrastructureScene {
  constructor(canvas, getLangFn, onSelectHost = null) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.getLang = getLangFn || (() => 'en');
    this.onSelectHost = onSelectHost;
    this.state = null;
    this.diagnostics = null;
    this.selectedHostId = null;
    this.hoveredHostId = null;
    this.hostHitboxes = [];
    this.rafId = null;
    this.lastDraw = 0;
    this.tick = 0;
    this.flashTimer = 0;
    this.flashColor = '#229267';
    this.reducedMotion = false;

    this._bindInteractions();
  }

  _bindInteractions() {
    const getCanvasCoords = (evt) => {
      const rect = this.canvas.getBoundingClientRect();
      if (!rect.width || !rect.height) return { x: -1, y: -1 };
      return {
        x: ((evt.clientX - rect.left) / rect.width) * this.canvas.width,
        y: ((evt.clientY - rect.top) / rect.height) * this.canvas.height
      };
    };

    const hitHost = (x, y) => {
      for (const box of this.hostHitboxes) {
        if (x >= box.x - 6 && x <= box.x + box.w + 6 && y >= box.y - 6 && y <= box.y + box.h + 8) {
          return box.hostId;
        }
      }
      return null;
    };

    this.canvas.addEventListener('mousemove', (e) => {
      const { x, y } = getCanvasCoords(e);
      const hit = hitHost(x, y);
      if (hit !== this.hoveredHostId) {
        this.hoveredHostId = hit;
        this.canvas.style.cursor = hit ? 'pointer' : 'default';
        this.drawFrame();
      }
    });

    this.canvas.addEventListener('mouseleave', () => {
      if (this.hoveredHostId !== null) {
        this.hoveredHostId = null;
        this.drawFrame();
      }
    });

    this.canvas.addEventListener('click', (e) => {
      const { x, y } = getCanvasCoords(e);
      const hit = hitHost(x, y);
      if (hit && this.onSelectHost) {
        this.selectedHostId = hit;
        this.onSelectHost(hit);
        this.drawFrame();
      }
    });
  }

  setState(state, { reducedMotion = false, selectedHostId = null, diagnostics = null } = {}) {
    const prevHosts = this.state?.hosts?.length || 0;
    const prevVis = this.state?.statistics?.lastVisualEvent;

    this.state = state;
    this.reducedMotion = Boolean(reducedMotion);
    this.selectedHostId = selectedHostId || state?.hosts?.[0]?.id || null;
    this.diagnostics = diagnostics;

    const targetH = (state?.hosts?.length || 1) >= 4 ? 320 : 290;
    if (this.canvas.height !== targetH) {
      this.canvas.height = targetH;
    }

    const curVis = state?.statistics?.lastVisualEvent;
    if (curVis && curVis !== prevVis) {
      this.flashTimer = 22;
      this.flashColor = curVis.type === 'overload' ? '#f46b79' : curVis.type === 'supertech' ? '#f1a3ce' : '#7fe2a8';
    } else if (state && state.hosts.length > prevHosts && prevHosts > 0) {
      this.flashTimer = 26;
      this.flashColor = '#f1a3ce';
    }

    this.drawFrame();
  }

  start() {
    if (this.rafId) return;
    const loop = (ts) => {
      this.rafId = requestAnimationFrame(loop);
      if (document.hidden || !this.state) return;
      const minInterval = this.reducedMotion ? 900 : 70;
      if (ts - this.lastDraw < minInterval) return;
      this.lastDraw = ts;
      this.tick++;
      if (this.flashTimer > 0) this.flashTimer--;
      this.drawFrame();
    };
    this.rafId = requestAnimationFrame(loop);
  }

  stop() {
    if (this.rafId) {
      cancelAnimationFrame(this.rafId);
      this.rafId = null;
    }
  }

  drawFrame() {
    const ctx = this.ctx;
    const state = this.state;
    if (!ctx || !state) return;

    const W = this.canvas.width;
    const H = this.canvas.height;
    const stage = getInfrastructureStage(state);
    const isDark = document.documentElement.getAttribute('data-theme') === 'dark' ||
      (!document.documentElement.getAttribute('data-theme') && window.matchMedia?.('(prefers-color-scheme: dark)').matches);

    const hosts = state.hosts || [];
    const superLvls = state.research?.supertechLevels || {};
    const hasQuantum = (superLvls.quantum_core || 0) > 0;
    const hasCryo = (superLvls.cryo_cooling || 0) > 0;
    const hasPhoton = (superLvls.photon_network || 0) > 0;
    const hasOrbital = (superLvls.orbital_datacenter || 0) > 0;

    const hostSeverity = new Map();
    for (const iss of this.diagnostics?.issues || []) {
      if (!iss.hostId) continue;
      const prev = hostSeverity.get(iss.hostId);
      if (iss.severity === 'critical' || !prev) hostSeverity.set(iss.hostId, iss.severity);
    }

    // 1. Backdrop & Room Environment
    const floorY = Math.round(H * 0.77);
    this._drawBackdrop(ctx, W, H, floorY, stage.level, isDark, { hasPhoton, hasOrbital, hasCryo });

    // 2. Stage-specific Room Architecture & Props
    if (stage.level <= 1) {
      this._drawHomeRoomProps(ctx, W, H, floorY, isDark, state, hostSeverity);
    } else if (stage.level <= 3) {
      this._drawServerRoomProps(ctx, W, H, floorY, isDark, { hasPhoton, hasCryo });
    } else if (stage.level <= 5) {
      this._drawDataCenterProps(ctx, W, H, floorY, { hasPhoton, hasCryo });
    } else {
      this._drawQuantumRoomProps(ctx, W, H, floorY, { hasOrbital, hasPhoton });
    }

    // 3. Render Clickable Physical Hosts (NO ugly "#1" text below!)
    this.hostHitboxes = [];
    const displayHosts = hosts.slice(0, 10);
    const count = displayHosts.length;
    const isRackStyle = stage.level >= 2;

    if (!isRackStyle) {
      this._drawHomePcUnits(ctx, W, floorY, displayHosts, hostSeverity, isDark);
    } else {
      this._drawRackUnits(ctx, W, floorY, displayHosts, hostSeverity, { hasQuantum, hasCryo });
    }

    // 4. Subtle upgrade / expansion highlight flash
    if (this.flashTimer > 0) {
      ctx.fillStyle = this.flashColor;
      ctx.globalAlpha = (this.flashTimer / 26) * 0.16;
      ctx.fillRect(0, 0, W, H);
      ctx.globalAlpha = 1;
    }
  }

  _drawBackdrop(ctx, W, H, floorY, level, isDark, fx) {
    const bgTop = level >= 6 ? '#0b1024' : level >= 4 ? '#0e181d' : level >= 2 ? '#121c20' : (isDark ? '#152026' : '#dcebe3');
    const bgBot = level >= 6 ? '#1b1230' : level >= 4 ? '#152429' : level >= 2 ? '#1a272b' : (isDark ? '#1f2c32' : '#c9dfd4');
    const grad = ctx.createLinearGradient(0, 0, 0, floorY);
    grad.addColorStop(0, bgTop);
    grad.addColorStop(1, bgBot);
    ctx.fillStyle = grad;
    ctx.fillRect(0, 0, W, floorY);

    // Subtle vertical architectural wall panels
    ctx.fillStyle = isDark || level >= 2 ? 'rgba(255,255,255,0.025)' : 'rgba(255,255,255,0.22)';
    for (let x = 24; x < W; x += 96) {
      ctx.fillRect(x, 0, 2, floorY);
    }

    // Baseboard trim
    ctx.fillStyle = level >= 6 ? '#31234d' : (isDark || level >= 2 ? '#293940' : '#9eb9ac');
    ctx.fillRect(0, floorY - 7, W, 7);

    // Floor with perspective grid
    const floorGrad = ctx.createLinearGradient(0, floorY, 0, H);
    if (level >= 6) {
      floorGrad.addColorStop(0, '#16142e');
      floorGrad.addColorStop(1, '#0d0c1c');
    } else if (level >= 2 || isDark) {
      floorGrad.addColorStop(0, '#1c282d');
      floorGrad.addColorStop(1, '#121a1e');
    } else {
      floorGrad.addColorStop(0, '#b5cfc3');
      floorGrad.addColorStop(1, '#9ab9ab');
    }
    ctx.fillStyle = floorGrad;
    ctx.fillRect(0, floorY, W, H - floorY);

    ctx.strokeStyle = level >= 6
      ? 'rgba(241,163,206,0.20)'
      : fx.hasCryo
        ? 'rgba(120,186,247,0.20)'
        : 'rgba(34,146,103,0.16)';
    ctx.lineWidth = 1;
    for (let x = -40; x < W + 40; x += 44) {
      ctx.beginPath();
      ctx.moveTo(x, floorY);
      ctx.lineTo(x + (x - W / 2) * 0.25, H);
      ctx.stroke();
    }
    for (let y = floorY + 14; y < H; y += 18) {
      ctx.beginPath();
      ctx.moveTo(0, y);
      ctx.lineTo(W, y);
      ctx.stroke();
    }
  }

  _drawHomeRoomProps(ctx, W, H, floorY, isDark, state, hostSeverity) {
    // 1. Cozy framed pixel window on the left with sky, moon/sun, clouds/stars, sill & potted cactus
    const wx = 34;
    const wy = 24;
    const ww = 134;
    const wh = 96;

    // Soft window ambient light wash on the wall
    const wash = ctx.createRadialGradient(wx + ww / 2, wy + wh / 2, 20, wx + ww / 2, wy + wh / 2, 130);
    wash.addColorStop(0, isDark ? 'rgba(127,226,168,0.10)' : 'rgba(255,255,255,0.34)');
    wash.addColorStop(1, 'rgba(0,0,0,0)');
    ctx.fillStyle = wash;
    ctx.fillRect(0, 0, wx + ww + 90, floorY);

    // Sky gradient inside window
    const sky = ctx.createLinearGradient(wx, wy, wx, wy + wh);
    if (isDark) {
      sky.addColorStop(0, '#0d1b2e');
      sky.addColorStop(0.65, '#19324a');
      sky.addColorStop(1, '#264556');
    } else {
      sky.addColorStop(0, '#7cc6eb');
      sky.addColorStop(0.7, '#b9e3f5');
      sky.addColorStop(1, '#e1f4ec');
    }
    ctx.fillStyle = sky;
    ctx.fillRect(wx, wy, ww, wh);

    // Distant blocky Minecraft-inspired hills + pixel clouds / stars
    if (isDark) {
      ctx.fillStyle = '#fef6d4';
      ctx.fillRect(wx + ww - 28, wy + 14, 12, 12); // Pixel moon
      ctx.fillStyle = '#0d1b2e';
      ctx.fillRect(wx + ww - 22, wy + 14, 6, 6);
      // Twinkling pixel stars
      const stars = [[18, 16], [42, 26], [68, 12], [90, 28], [26, 40], [56, 36]];
      for (let i = 0; i < stars.length; i++) {
        const [sx, sy] = stars[i];
        ctx.fillStyle = (this.tick + i * 3) % 14 < 10 ? '#e6f5ee' : '#7fe2a8';
        ctx.fillRect(wx + sx, wy + sy, 2, 2);
      }
      ctx.fillStyle = '#142c33';
    } else {
      ctx.fillStyle = '#ffdf78';
      ctx.fillRect(wx + ww - 28, wy + 12, 14, 14); // Pixel sun
      // Slow drifting pixel cloud
      const cloudOffset = Math.floor((this.tick * 0.35) % 60);
      ctx.fillStyle = 'rgba(255,255,255,0.88)';
      ctx.fillRect(wx + 12 + (cloudOffset % 44), wy + 18, 28, 7);
      ctx.fillRect(wx + 18 + (cloudOffset % 44), wy + 14, 16, 5);
      ctx.fillStyle = '#5ba87f';
    }
    // Blocky hills silhouette
    ctx.fillRect(wx, wy + wh - 24, 34, 24);
    ctx.fillRect(wx + 34, wy + wh - 32, 42, 32);
    ctx.fillRect(wx + 76, wy + wh - 20, 32, 20);
    ctx.fillRect(wx + 108, wy + wh - 28, 26, 28);

    // Window frame & mullions
    ctx.strokeStyle = isDark ? '#3a4f59' : '#6f9484';
    ctx.lineWidth = 4;
    ctx.strokeRect(wx, wy, ww, wh);
    ctx.lineWidth = 2.5;
    ctx.beginPath();
    ctx.moveTo(wx + ww / 2, wy); ctx.lineTo(wx + ww / 2, wy + wh);
    ctx.moveTo(wx, wy + wh * 0.56); ctx.lineTo(wx + ww, wy + wh * 0.56);
    ctx.stroke();

    // Window sill + cute pixel potted plant
    ctx.fillStyle = isDark ? '#4a3d35' : '#b28f73';
    ctx.fillRect(wx - 8, wy + wh, ww + 16, 8);
    // Terracotta pot
    ctx.fillStyle = '#c86c4e';
    ctx.fillRect(wx + 14, wy + wh - 11, 14, 11);
    ctx.fillRect(wx + 12, wy + wh - 14, 18, 4);
    // Green cactus / succulent
    ctx.fillStyle = '#36b57c';
    ctx.fillRect(wx + 17, wy + wh - 26, 8, 12);
    ctx.fillRect(wx + 13, wy + wh - 22, 4, 6);
    ctx.fillRect(wx + 25, wy + wh - 24, 4, 7);
    ctx.fillStyle = '#f1a3ce';
    ctx.fillRect(wx + 19, wy + wh - 29, 4, 3); // Tiny pink flower

    // 2. Wall shelf on right with Minecraft grass block trophy & poster
    const rx = W - 188;
    ctx.fillStyle = isDark ? '#1a272d' : '#f2f8f5';
    ctx.fillRect(rx + 68, 26, 78, 56);
    ctx.strokeStyle = isDark ? '#334852' : '#85ab9a';
    ctx.lineWidth = 2;
    ctx.strokeRect(rx + 68, 26, 78, 56);
    // Mini pixel Hiko emblem inside poster
    ctx.fillStyle = '#229267';
    ctx.fillRect(rx + 80, 38, 18, 32);
    ctx.fillStyle = '#f1a3ce';
    ctx.fillRect(rx + 106, 46, 26, 16);
    ctx.fillStyle = '#7fe2a8';
    ctx.fillRect(rx + 106, 38, 26, 6);

    // Floating wood shelf
    ctx.fillStyle = isDark ? '#4a3d35' : '#ad8c72';
    ctx.fillRect(rx - 14, 96, 168, 7);
    // Pixel grass block cube on shelf
    ctx.fillStyle = '#7d563c';
    ctx.fillRect(rx + 4, 78, 18, 18);
    ctx.fillStyle = '#3fb879';
    ctx.fillRect(rx + 4, 78, 18, 6);
    ctx.fillRect(rx + 8, 84, 5, 3);
    // Mini status server lamp on shelf
    ctx.fillStyle = isDark ? '#26353c' : '#5e7a6f';
    ctx.fillRect(rx + 34, 82, 16, 14);
    ctx.fillStyle = this.tick % 10 < 7 ? '#7fe2a8' : '#229267';
    ctx.fillRect(rx + 38, 86, 8, 4);

    // 3. Wide Wooden Workstation Desk
    const deskX = 66;
    const deskW = W - 132;
    const deskTopY = floorY - 38;
    // Shadow under desk
    ctx.fillStyle = 'rgba(0,0,0,0.22)';
    ctx.fillRect(deskX + 12, floorY - 4, deskW - 24, 9);
    // Legs & crossbar
    ctx.fillStyle = isDark ? '#273136' : '#5b6c65';
    ctx.fillRect(deskX + 16, deskTopY + 12, 12, 26);
    ctx.fillRect(deskX + deskW - 28, deskTopY + 12, 12, 26);
    ctx.fillRect(deskX + 28, deskTopY + 26, deskW - 56, 5);
    // Desk tabletop
    ctx.fillStyle = isDark ? '#544136' : '#bd997d';
    ctx.fillRect(deskX, deskTopY, deskW, 12);
    ctx.fillStyle = isDark ? '#695244' : '#d2b094';
    ctx.fillRect(deskX, deskTopY, deskW, 3);

    // 4. Live TPS Mini-Monitor on Left Side of Desk
    const monX = deskX + 46;
    const monY = deskTopY - 62;
    const monW = 86;
    const monH = 50;
    // Stand
    ctx.fillStyle = '#253137';
    ctx.fillRect(monX + 35, deskTopY - 12, 16, 12);
    ctx.fillRect(monX + 22, deskTopY - 4, 42, 4);
    // Monitor bezel
    ctx.fillStyle = '#182126';
    ctx.fillRect(monX, monY, monW, monH);
    ctx.strokeStyle = '#384c54';
    ctx.lineWidth = 2;
    ctx.strokeRect(monX, monY, monW, monH);
    // Screen glow
    ctx.fillStyle = '#0d191c';
    ctx.fillRect(monX + 4, monY + 4, monW - 8, monH - 10);
    // Live TPS sparkline inside monitor
    const anyCrit = [...hostSeverity.values()].includes('critical');
    const anyWarn = [...hostSeverity.values()].includes('warn');
    const lineColor = anyCrit ? '#f46b79' : anyWarn ? '#f5bc58' : '#7fe2a8';
    ctx.strokeStyle = lineColor;
    ctx.lineWidth = 1.6;
    ctx.beginPath();
    for (let px = 0; px <= monW - 14; px += 6) {
      const wave = Math.sin((this.tick * 0.35) + px * 0.18) * (anyCrit ? 7 : 3);
      const py = monY + (anyCrit ? 28 : 18) + wave;
      if (px === 0) ctx.moveTo(monX + 7 + px, py);
      else ctx.lineTo(monX + 7 + px, py);
    }
    ctx.stroke();
    // Monitor power LED
    ctx.fillStyle = lineColor;
    ctx.fillRect(monX + monW - 10, monY + monH - 5, 4, 2);

    // Mini keyboard + coffee mug in front of monitor
    ctx.fillStyle = '#222d32';
    ctx.fillRect(monX + 10, deskTopY - 4, 54, 4);
    ctx.fillStyle = '#f1a3ce';
    ctx.fillRect(monX + 94, deskTopY - 11, 10, 11); // Mug
    ctx.strokeStyle = '#f1a3ce';
    ctx.lineWidth = 1.5;
    ctx.strokeRect(monX + 104, deskTopY - 9, 4, 6);
    if (!this.reducedMotion) {
      ctx.fillStyle = 'rgba(255,255,255,0.35)';
      const steamY = (this.tick % 12) * 0.5;
      ctx.fillRect(monX + 97, deskTopY - 17 - steamY, 2, 4);
      ctx.fillRect(monX + 101, deskTopY - 19 - steamY, 2, 4);
    }

    // 5. Dual-Antenna Wi-Fi Router on Right Side of Desk
    const rtrX = deskX + deskW - 112;
    const rtrY = deskTopY - 14;
    ctx.fillStyle = '#212d33';
    ctx.fillRect(rtrX, rtrY, 54, 14);
    ctx.strokeStyle = '#3c4f58';
    ctx.lineWidth = 1.5;
    ctx.strokeRect(rtrX, rtrY, 54, 14);
    // Antennas
    ctx.fillStyle = '#33454d';
    ctx.fillRect(rtrX + 6, rtrY - 22, 3, 22);
    ctx.fillRect(rtrX + 45, rtrY - 22, 3, 22);
    // Blinking network LEDs
    for (let l = 0; l < 4; l++) {
      const on = ((this.tick + l * 2) % 7) < 5;
      ctx.fillStyle = l === 3 ? (on ? '#f1a3ce' : '#5c334a') : (on ? '#7fe2a8' : '#1b5840');
      ctx.fillRect(rtrX + 8 + l * 10, rtrY + 5, 5, 4);
    }
  }

  _drawHomePcUnits(ctx, W, floorY, displayHosts, hostSeverity, isDark) {
    const count = displayHosts.length;
    const deskTopY = floorY - 38;
    const unitW = count === 1 ? 116 : Math.min(104, Math.floor((W - 410) / Math.max(2, count)));
    const unitH = count === 1 ? 114 : 104;
    const gap = count === 1 ? 0 : 18;
    const totalW = count * unitW + (count - 1) * gap;
    const startX = Math.round((W - totalW) / 2) + (count === 1 ? 26 : 16);
    const baseY = deskTopY - unitH;

    for (let i = 0; i < count; i++) {
      const h = displayHosts[i];
      const x = startX + i * (unitW + gap);
      const y = baseY;
      this.hostHitboxes.push({ hostId: h.id, x, y, w: unitW, h: unitH });

      const maxed = isHostMaxed(h);
      const running = h.status === 'running';
      const isSelected = h.id === this.selectedHostId;
      const isHovered = h.id === this.hoveredHostId;
      const sev = hostSeverity.get(h.id) || null;
      const ramTier = h.parts.ram || 0;
      const cpuTier = h.parts.cpu || 0;
      const coolTier = h.parts.cooling || 0;
      const tierSum = REQUIRED_PART_IDS.reduce((a, p) => a + (h.parts[p] || 0), 0);
      const fillPct = tierSum / (REQUIRED_PART_IDS.length * MAX_PART_TIER);

      // Soft ambient PC underglow on desk
      if (running) {
        const glowColor = sev === 'critical' ? 'rgba(244,107,121,0.22)' : maxed ? 'rgba(241,163,206,0.22)' : 'rgba(127,226,168,0.18)';
        ctx.fillStyle = glowColor;
        ctx.fillRect(x - 6, y + unitH - 2, unitW + 12, 5);
      }

      // Selection / hover corner brackets (clean, modern game-UI highlight)
      if (isSelected || isHovered) {
        this._drawCornerBrackets(ctx, x - 6, y - 6, unitW + 12, unitH + 12, isSelected ? '#f1a3ce' : '#7fe2a8');
      }

      // PC Tower Chassis Body
      ctx.fillStyle = maxed ? '#162825' : (isDark ? '#1d272c' : '#26343a');
      ctx.fillRect(x, y, unitW, unitH);
      ctx.strokeStyle = !running
        ? '#6b757a'
        : sev === 'critical'
          ? (this.tick % 8 < 4 ? '#f46b79' : '#f5bc58')
          : sev === 'warn'
            ? '#f5bc58'
            : maxed
              ? '#f1a3ce'
              : '#229267';
      ctx.lineWidth = 2.5;
      ctx.strokeRect(x, y, unitW, unitH);

      // Top bezel strip + power button
      ctx.fillStyle = '#12191c';
      ctx.fillRect(x + 2, y + 2, unitW - 4, 14);
      ctx.fillStyle = !running ? '#6b757a' : sev === 'critical' ? '#f46b79' : '#7fe2a8';
      ctx.fillRect(x + 8, y + 6, 7, 5);
      // Mini hardware completion bar in top bezel
      ctx.fillStyle = '#223137';
      ctx.fillRect(x + 22, y + 7, unitW - 30, 4);
      ctx.fillStyle = maxed ? '#f1a3ce' : '#229267';
      ctx.fillRect(x + 22, y + 7, Math.max(4, Math.round((unitW - 30) * fillPct)), 4);

      // Tempered-glass interior window showing real parts (CPU block, RAM sticks, spinning fan, drive bays)
      const gx = x + 8;
      const gy = y + 22;
      const gw = unitW - 16;
      const gh = unitH - 34;
      ctx.fillStyle = '#0e1619';
      ctx.fillRect(gx, gy, gw, gh);
      ctx.strokeStyle = '#2b3e46';
      ctx.lineWidth = 1.5;
      ctx.strokeRect(gx, gy, gw, gh);

      // Motherboard backplate subtle lines
      ctx.fillStyle = '#162328';
      ctx.fillRect(gx + 3, gy + 3, gw - 6, gh - 6);

      // CPU Cooler / Waterblock (left inside glass)
      const fx = gx + 20;
      const fy = gy + 24;
      ctx.fillStyle = '#0b1114';
      ctx.beginPath(); ctx.arc(fx, fy, 13, 0, Math.PI * 2); ctx.fill();
      ctx.strokeStyle = coolTier >= 3 ? '#78baf7' : (cpuTier >= 3 ? '#f1a3ce' : '#7fe2a8');
      ctx.lineWidth = 1.6;
      if (running) {
        const ang = (this.tick * (0.34 + coolTier * 0.14)) % (Math.PI * 2);
        for (let b = 0; b < 3; b++) {
          const a = ang + (b * Math.PI * 2) / 3;
          ctx.beginPath();
          ctx.moveTo(fx, fy);
          ctx.lineTo(fx + Math.cos(a) * 10, fy + Math.sin(a) * 10);
          ctx.stroke();
        }
      }
      ctx.beginPath(); ctx.arc(fx, fy, 13, 0, Math.PI * 2); ctx.stroke();

      // RAM Sticks (1 to 4 glowing sticks depending on RAM tier!)
      const ramSticks = Math.min(4, Math.max(1, ramTier + 1));
      for (let r = 0; r < ramSticks; r++) {
        const rxPos = gx + 42 + r * 7;
        if (rxPos + 4 < gx + gw - 4) {
          ctx.fillStyle = running ? (r % 2 === 0 ? '#7fe2a8' : '#f1a3ce') : '#3c4a50';
          ctx.fillRect(rxPos, gy + 11, 4, 24);
        }
      }

      // Bottom PSU shroud + drive activity LEDs
      ctx.fillStyle = '#182429';
      ctx.fillRect(gx + 2, gy + gh - 18, gw - 4, 16);
      for (let d = 0; d < 4; d++) {
        const blink = running && ((this.tick + i * 3 + d * 4) % 8 < 5);
        ctx.fillStyle = sev === 'critical'
          ? (blink ? '#f46b79' : '#64262e')
          : blink
            ? (d % 2 === 0 ? '#7fe2a8' : '#f1a3ce')
            : '#24353c';
        ctx.fillRect(gx + 8 + d * 12, gy + gh - 12, 7, 4);
      }

      // Small glass diagonal shine highlight
      ctx.strokeStyle = 'rgba(255,255,255,0.06)';
      ctx.lineWidth = 3;
      ctx.beginPath();
      ctx.moveTo(gx + 6, gy + 12);
      ctx.lineTo(gx + 22, gy + 3);
      ctx.stroke();

      // Rubber PC feet resting cleanly on desk
      ctx.fillStyle = '#101619';
      ctx.fillRect(x + 8, y + unitH, 14, 3);
      ctx.fillRect(x + unitW - 22, y + unitH, 14, 3);
    }
  }

  _drawServerRoomProps(ctx, W, H, floorY, isDark, fx) {
    // Overhead cable tray with live animated fiber pulses
    ctx.fillStyle = '#202e34';
    ctx.fillRect(18, 16, W - 36, 12);
    ctx.strokeStyle = '#334852';
    ctx.lineWidth = 1.5;
    ctx.strokeRect(18, 16, W - 36, 12);

    const pulseX = ((this.tick * 8) % (W - 70)) + 28;
    ctx.fillStyle = fx.hasPhoton ? '#f1a3ce' : '#7fe2a8';
    ctx.fillRect(pulseX, 20, 28, 4);
    ctx.fillRect(((pulseX + 280) % (W - 70)) + 28, 20, 20, 4);

    // Wall-mounted precision AC unit on right
    const acX = W - 134;
    ctx.fillStyle = isDark ? '#25353c' : '#354a52';
    ctx.fillRect(acX, 40, 108, 28);
    ctx.strokeStyle = fx.hasCryo ? '#78baf7' : '#3f5a64';
    ctx.strokeRect(acX, 40, 108, 28);
    ctx.fillStyle = fx.hasCryo ? '#78baf7' : '#7fe2a8';
    ctx.fillRect(acX + 10, 56, 88, 3);
  }

  _drawDataCenterProps(ctx, W, H, floorY, fx) {
    // Twin overhead LED light strips + dual fiber buses
    ctx.fillStyle = '#18262c';
    ctx.fillRect(16, 12, W - 32, 16);
    const p1 = ((this.tick * 10) % (W - 80)) + 26;
    ctx.fillStyle = fx.hasCryo ? '#78baf7' : '#7fe2a8';
    ctx.fillRect(p1, 16, 36, 4);
    ctx.fillStyle = '#f1a3ce';
    ctx.fillRect(((p1 + 310) % (W - 80)) + 26, 21, 26, 4);

    // Subtle cold-aisle floor glow
    const glow = ctx.createLinearGradient(0, floorY, 0, H);
    glow.addColorStop(0, fx.hasCryo ? 'rgba(120,186,247,0.16)' : 'rgba(127,226,168,0.12)');
    glow.addColorStop(1, 'rgba(0,0,0,0)');
    ctx.fillStyle = glow;
    ctx.fillRect(0, floorY, W, H - floorY);
  }

  _drawQuantumRoomProps(ctx, W, H, floorY, fx) {
    // Deep orbital/quantum viewport band
    ctx.fillStyle = '#191438';
    ctx.fillRect(20, 12, W - 40, 18);
    const p1 = ((this.tick * 11) % (W - 80)) + 28;
    ctx.fillStyle = '#7fe2a8';
    ctx.fillRect(p1, 16, 38, 4);
    ctx.fillStyle = '#f1a3ce';
    ctx.fillRect(((p1 + 260) % (W - 80)) + 28, 22, 32, 4);

    if (fx.hasOrbital) {
      for (let i = 0; i < 24; i++) {
        ctx.fillStyle = (this.tick + i) % 12 < 8 ? '#eff5f2' : '#f1a3ce';
        ctx.fillRect((i * 53 + 22) % (W - 44) + 22, 36 + ((i * 19) % 28), 2, 2);
      }
    }
  }

  _drawRackUnits(ctx, W, floorY, displayHosts, hostSeverity, { hasQuantum, hasCryo }) {
    const count = displayHosts.length;
    const unitW = Math.min(76, Math.floor((W - 80) / Math.max(4, count)) - 10);
    const unitH = Math.min(164, floorY - 52);
    const gap = count <= 4 ? 18 : 11;
    const totalW = count * unitW + (count - 1) * gap;
    const startX = Math.round((W - totalW) / 2);
    const baseY = floorY - unitH;

    for (let i = 0; i < count; i++) {
      const h = displayHosts[i];
      const x = startX + i * (unitW + gap);
      const y = baseY;
      this.hostHitboxes.push({ hostId: h.id, x, y, w: unitW, h: unitH });

      const maxed = isHostMaxed(h);
      const running = h.status === 'running';
      const isSelected = h.id === this.selectedHostId;
      const isHovered = h.id === this.hoveredHostId;
      const sev = hostSeverity.get(h.id) || null;
      const tierSum = REQUIRED_PART_IDS.reduce((a, p) => a + (h.parts[p] || 0), 0);
      const fillPct = tierSum / (REQUIRED_PART_IDS.length * MAX_PART_TIER);

      if (isSelected || isHovered) {
        this._drawCornerBrackets(ctx, x - 5, y - 5, unitW + 10, unitH + 10, isSelected ? '#f1a3ce' : '#7fe2a8');
      }

      // Floor reflection shadow
      ctx.fillStyle = 'rgba(0,0,0,0.28)';
      ctx.fillRect(x + 2, y + unitH, unitW - 4, 5);

      // Rack cabinet
      ctx.fillStyle = maxed ? '#162926' : '#1d272c';
      ctx.fillRect(x, y, unitW, unitH);
      ctx.strokeStyle = !running
        ? '#6b757a'
        : sev === 'critical'
          ? (this.tick % 8 < 4 ? '#f46b79' : '#f5bc58')
          : sev === 'warn'
            ? '#f5bc58'
            : maxed
              ? '#f1a3ce'
              : '#229267';
      ctx.lineWidth = maxed ? 2.5 : 2;
      ctx.strokeRect(x, y, unitW, unitH);

      // Server blades
      const slotRows = 6;
      for (let r = 0; r < slotRows; r++) {
        const sy = y + 10 + r * 20;
        ctx.fillStyle = '#0f1619';
        ctx.fillRect(x + 6, sy, unitW - 12, 13);

        if (running) {
          const blink = ((this.tick + i * 3 + r * 5) % 9) < 6;
          ctx.fillStyle = sev === 'critical'
            ? '#f46b79'
            : sev === 'warn'
              ? '#f5bc58'
              : (r % 2 === 0 ? (blink ? '#7fe2a8' : '#229267') : (blink ? '#f1a3ce' : '#7b4863'));
          ctx.fillRect(x + 10, sy + 4, 5, 5);
          const barW = Math.round((unitW - 30) * Math.min(1, fillPct * 1.12));
          ctx.fillStyle = hasCryo ? '#78baf7' : sev === 'critical' ? '#f46b79' : '#229267';
          ctx.fillRect(x + 19, sy + 5, Math.max(4, barW), 3);
        }
      }

      // Cooling fan in bottom bay
      const coolTier = h.parts.cooling || 0;
      if (running) {
        const fx = x + unitW - 14;
        const fy = y + unitH - 14;
        ctx.fillStyle = '#0c1215';
        ctx.beginPath(); ctx.arc(fx, fy, 8, 0, Math.PI * 2); ctx.fill();
        ctx.strokeStyle = coolTier >= 3 ? '#78baf7' : '#7fe2a8';
        ctx.lineWidth = 1.5;
        const ang = (this.tick * (0.35 + coolTier * 0.14)) % (Math.PI * 2);
        for (let b = 0; b < 3; b++) {
          const a = ang + (b * Math.PI * 2) / 3;
          ctx.beginPath();
          ctx.moveTo(fx, fy);
          ctx.lineTo(fx + Math.cos(a) * 6.5, fy + Math.sin(a) * 6.5);
          ctx.stroke();
        }
      }

      // Quantum holographic core floating above maxed racks
      if (hasQuantum && maxed) {
        const bob = Math.sin(this.tick * 0.25 + i) * 3;
        ctx.fillStyle = '#f1a3ce';
        ctx.fillRect(x + unitW / 2 - 5, y - 16 + bob, 10, 10);
        ctx.fillStyle = '#7fe2a8';
        ctx.fillRect(x + unitW / 2 - 2.5, y - 13.5 + bob, 5, 5);
      }
    }
  }

  _drawCornerBrackets(ctx, x, y, w, h, color) {
    const len = 10;
    ctx.strokeStyle = color;
    ctx.lineWidth = 2.5;
    ctx.beginPath();
    // Top-left
    ctx.moveTo(x, y + len); ctx.lineTo(x, y); ctx.lineTo(x + len, y);
    // Top-right
    ctx.moveTo(x + w - len, y); ctx.lineTo(x + w, y); ctx.lineTo(x + w, y + len);
    // Bottom-left
    ctx.moveTo(x, y + h - len); ctx.lineTo(x, y + h); ctx.lineTo(x + len, y + h);
    // Bottom-right
    ctx.moveTo(x + w - len, y + h); ctx.lineTo(x + w, y + h); ctx.lineTo(x + w, y + h - len);
    ctx.stroke();
  }
}
