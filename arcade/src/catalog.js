/**
 * Lazy-loaded v0.2.0 verified Modrinth catalog store (1,166 Content & Optimization mods/plugins).
 * Zero dependency management — automatically filters to mods compatible with the selected server!
 */

export class CatalogStore {
  constructor() {
    this.index = null;
    this.loadedChunks = new Set();
    this.entriesById = new Map();
    this.loadingIndex = null;
  }

  async ensureIndex() {
    if (this.index) return this.index;
    if (!this.loadingIndex) {
      this.loadingIndex = fetch('./data/catalog-index.json')
        .then((r) => {
          if (!r.ok) throw new Error(`HTTP ${r.status}`);
          return r.json();
        })
        .then((idx) => {
          this.index = idx;
          return idx;
        });
    }
    return this.loadingIndex;
  }

  async ensureChunk(chunkIdx) {
    await this.ensureIndex();
    if (this.loadedChunks.has(chunkIdx)) return;
    const meta = this.index.chunks[chunkIdx];
    if (!meta) return;
    const res = await fetch(`./data/catalog-chunks/${meta.file}`);
    if (!res.ok) throw new Error(`Failed loading chunk ${meta.file}`);
    const items = await res.json();
    for (const item of items) this.entriesById.set(item.id, item);
    this.loadedChunks.add(chunkIdx);
  }

  async ensureEntries(ids) {
    await this.ensureIndex();
    const chunksNeeded = new Set();
    for (const id of ids) {
      if (this.entriesById.has(id)) continue;
      const row = this.index.searchIndex.find((r) => r[0] === id);
      if (row) chunksNeeded.add(row[11]);
    }
    await Promise.all([...chunksNeeded].map((ci) => this.ensureChunk(ci)));
  }

  /**
   * Tuple format:
   * [id, slug, title, typeNum(0=mod,1=plugin,2=dual), catNum(0=content,1=optimization),
   *  recommended(0/1), setupCostCents, versions[], loaders[], tags[], benefitText, chunkIdx]
   */
  search({
    query = '',
    version = '',
    loader = '',
    tab = 'recommended', // 'recommended' | 'content' | 'optimization' | 'installed'
    sort = 'popular',    // 'popular' | 'cheap' | 'name'
    installedIds = new Set(),
    page = 1,
    pageSize = 18
  } = {}) {
    if (!this.index) return { items: [], total: 0, page: 1, totalPages: 1 };
    const q = String(query || '').trim().toLowerCase();
    const matched = [];

    for (let i = 0; i < this.index.searchIndex.length; i++) {
      const row = this.index.searchIndex[i];
      const [id, slug, title, typeNum, catNum, rec, costCents, versions, loaders, tags, benefitText, chunkIdx] = row;

      // Silent automatic compatibility filtering for the selected server (Vanilla/Fabric/Forge/NeoForge)
      if (version && loader) {
        if (!versions.includes(version) || !loaders.includes(loader)) continue;
        if ((loader === 'fabric' || loader === 'forge' || loader === 'neoforge') && typeNum === 1) continue;
      }

      const isInstalled = installedIds.has(id);
      if (tab === 'installed' && !isInstalled) continue;
      if (tab === 'content' && catNum !== 0) continue;
      if (tab === 'optimization' && catNum !== 1) continue;
      if (tab === 'recommended' && rec !== 1) continue;

      if (q && !title.toLowerCase().includes(q) && !slug.toLowerCase().includes(q) &&
          !benefitText.toLowerCase().includes(q) && !tags.some((tg) => tg.includes(q))) {
        continue;
      }

      matched.push({
        id, slug, title, typeNum,
        category: catNum === 1 ? 'optimization' : 'content',
        recommended: rec === 1,
        costCents,
        tags,
        benefitText,
        chunkIdx,
        popRank: i
      });
    }

    if (sort === 'cheap') matched.sort((a, b) => a.costCents - b.costCents || a.popRank - b.popRank);
    else if (sort === 'name') matched.sort((a, b) => a.title.localeCompare(b.title));

    const total = matched.length;
    const totalPages = Math.max(1, Math.ceil(total / pageSize));
    const safePage = Math.max(1, Math.min(totalPages, page));
    const start = (safePage - 1) * pageSize;
    return { items: matched.slice(start, start + pageSize), total, page: safePage, totalPages };
  }
}
