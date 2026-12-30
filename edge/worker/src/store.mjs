// store.mjs - a machine in the SQLite of its Durable Object.
//
//   image, page   the machine at rest (edge/host/image.mjs), one 64 KB page a
//                 row, each with its checksum. A save writes the pages that
//                 changed. In memory there are only the checksums.
//   home          the files of /home and /app/usr once more, for a boot that
//                 cannot use the image: one of another build, or a damaged one
//   guest, parcel the apps that came from another machine (guests.mjs), and the
//                 image of each: as it came while it is here, as it goes after
//   wake          one row: how often in a row the machine was woken by its alarm
//                 and did not come to rest, and how the last time went (JSON)
//   broken_*      the last damaged image, for looking into it
//
// A save is one transaction, so what is stored is always one moment.

import { crc32, checkPage } from '../../host/image.mjs';

const HOMES = ['/home', '/app/usr'];  // what the people put there
const PART_BYTES = 1024 * 1024;      // of a file, a row; a row may have 8 MB

const IMAGE_COLUMNS = 'id INTEGER PRIMARY KEY CHECK (id = 1), build TEXT NOT NULL, memory_bytes INTEGER NOT NULL, ' +
  'stack INTEGER NOT NULL, pages INTEGER NOT NULL, saved_at INTEGER NOT NULL, usable INTEGER NOT NULL';
const PAGE_COLUMNS = 'i INTEGER PRIMARY KEY, crc INTEGER NOT NULL, data BLOB NOT NULL';

export class Store {
  constructor(storage) {
    this.storage = storage;
    this.sql = storage.sql;
    // No table has an index beside itself: it would count as rows written.
    this.sql.exec(`
      CREATE TABLE IF NOT EXISTS image (${IMAGE_COLUMNS});
      CREATE TABLE IF NOT EXISTS page (${PAGE_COLUMNS});
      CREATE TABLE IF NOT EXISTS broken_image (${IMAGE_COLUMNS}, reason TEXT NOT NULL);
      CREATE TABLE IF NOT EXISTS broken_page (${PAGE_COLUMNS});
      CREATE TABLE IF NOT EXISTS home (path TEXT NOT NULL, part INTEGER NOT NULL, kind TEXT NOT NULL,
        size INTEGER NOT NULL, mtime TEXT NOT NULL, data BLOB NOT NULL, PRIMARY KEY (path, part)) WITHOUT ROWID;
      CREATE TABLE IF NOT EXISTS guest (id TEXT PRIMARY KEY, name TEXT NOT NULL, state TEXT NOT NULL, reason TEXT NOT NULL,
        pid INTEGER NOT NULL, gen INTEGER NOT NULL, arrived_at INTEGER NOT NULL) WITHOUT ROWID;
      CREATE TABLE IF NOT EXISTS parcel (id TEXT PRIMARY KEY, attributes BLOB NOT NULL, image BLOB NOT NULL) WITHOUT ROWID;
      CREATE TABLE IF NOT EXISTS wake (id INTEGER PRIMARY KEY CHECK (id = 1), tries INTEGER NOT NULL, last TEXT);
    `);
    this.sums = null;                // page number -> checksum, as stored
    this.files = null;               // path -> what listFiles() said when it was stored
  }

  // The saved image for Machine.resume(), its pages one by one as they are
  // asked for; null when there is none to use. Reading a page throws when it is
  // damaged.
  image() {
    const [row] = this.sql.exec('SELECT * FROM image').toArray();
    if (!row || !row.usable) return null;
    return { build: row.build, memoryBytes: row.memory_bytes, stack: row.stack, pages: this.storedPages(row.pages) };
  }

  // Whether there is an image that this build can go on from.
  hasImage(build) {
    return this.sql.exec('SELECT build FROM image WHERE usable = 1').toArray()[0]?.build === build;
  }

  wake() {
    const [row] = this.sql.exec('SELECT tries, last FROM wake').toArray();
    return { tries: row?.tries || 0, last: row?.last ? JSON.parse(row.last) : null };
  }

  putWake({ tries, last }) {
    this.sql.exec('INSERT OR REPLACE INTO wake VALUES (1, ?, ?)', tries, last && JSON.stringify(last));
  }

  *storedPages(expected) {
    const sums = new Map();
    for (const { i, crc, data } of this.sql.exec('SELECT i, crc, data FROM page ORDER BY i')) {
      const page = new Uint8Array(data);
      checkPage(i, page, crc);
      sums.set(i, crc);
      yield [i, page];
    }
    if (sums.size !== expected) throw new Error(`edge image: ${sums.size} pages instead of ${expected}`);
    this.sums = sums;
  }

  // Puts the image aside. One generation is kept.
  keepBroken(reason) {
    this.storage.transactionSync(() => {
      this.sql.exec('DELETE FROM broken_image; DELETE FROM broken_page;');
      this.sql.exec('INSERT INTO broken_image SELECT *, ? FROM image', reason);
      this.sql.exec('INSERT INTO broken_page SELECT * FROM page');
      // The next save must write every page, whatever the checksums say.
      this.sql.exec('DELETE FROM page');
      this.sql.exec('DELETE FROM image');
    });
    this.sums = new Map();
  }

  // From now on a boot, not this image; its pages stay for the next save to
  // compare with.
  dropImage() { this.sql.exec('UPDATE image SET usable = 0'); }

  // ---- the guests ----------------------------------------------------------

  guests() { return this.sql.exec('SELECT * FROM guest ORDER BY arrived_at').toArray(); }

  // undefined: none. withImage: with `attributes` and `image`, if it has them.
  guest(id, withImage = false) {
    const [guest] = this.sql.exec('SELECT * FROM guest WHERE id = ?', id).toArray();
    if (!guest || !withImage) return guest;
    const [parcel] = this.sql.exec('SELECT attributes, image FROM parcel WHERE id = ?', id).toArray();
    return { ...guest, attributes: parcel && new Uint8Array(parcel.attributes), image: parcel && new Uint8Array(parcel.image) };
  }

  addGuest({ id, name, state, reason, pid, gen }, attributes = null, image = null) {
    this.sql.exec('INSERT INTO guest VALUES (?, ?, ?, ?, ?, ?, ?)', id, name, state, reason, pid, gen, Date.now());
    if (image) this.sql.exec('INSERT INTO parcel VALUES (?, ?, ?)', id, attributes, image);
  }

  setGuest(id, state, reason) { this.sql.exec('UPDATE guest SET state = ?, reason = ? WHERE id = ?', state, reason, id); }

  takeGuest(id, attributes, image) {
    this.setGuest(id, 'taken', '');
    this.sql.exec('UPDATE parcel SET attributes = ?, image = ? WHERE id = ?', attributes, image, id);
  }

  // Together with the image of the machine that they were in: it must not go on.
  loseGuests(ids, reason) {
    this.storage.transactionSync(() => {
      for (const id of ids) this.setGuest(id, 'lost', reason);
      this.dropImage();
    });
  }

  // The row stays: a PUT that comes late must not start it again.
  endGuest(id) {
    this.storage.transactionSync(() => {
      this.sql.exec("INSERT INTO guest VALUES (?, '', 'done', '', -1, 0, ?) ON CONFLICT DO UPDATE SET state = 'done', reason = ''", id, Date.now());
      this.sql.exec('DELETE FROM parcel WHERE id = ?', id);
    });
  }

  // ---- the files -----------------------------------------------------------

  // Those of `home` for Machine.boot(), a directory before what is in it.
  *home() {
    const files = this.sql.exec("SELECT path, kind, size FROM home WHERE part = 0 ORDER BY path").toArray();
    for (const { path, kind, size } of files) {
      const data = new Uint8Array(size);
      let at = 0;
      if (kind === 'f') {
        for (const row of this.sql.exec('SELECT data FROM home WHERE path = ? ORDER BY part', path)) {
          data.set(new Uint8Array(row.data), at);
          at += row.data.byteLength;
        }
      }
      yield { path, kind, data };
    }
  }

  // Between two pumps. Returns what was written. also(): more for the same
  // transaction.
  save(machine, also) {
    const written = { rows: 0, pages: 0, files: 0 };
    let sums, files;
    this.storage.transactionSync(() => {
      // The files first: asking for them moves things in the machine's memory.
      files = this.saveHome(machine, written);
      sums = this.savePages(machine, written);
      also?.();
    });
    this.sums = sums;
    this.files = files;
    return written;
  }

  // The files alone, of a machine whose memory is of no more use.
  saveHomeOnly(machine) {
    this.files = this.storage.transactionSync(() => this.saveHome(machine, { rows: 0, files: 0 }));
  }

  savePages(machine, written) {
    const old = this.sums || new Map(this.sql.exec('SELECT i, crc FROM page').raw());
    const sums = new Map();
    const { build, memoryBytes, stack } = machine.header();
    for (const [i, page] of machine.pages()) {
      const crc = crc32(page);
      sums.set(i, crc);
      if (old.get(i) === crc) continue;
      // A copy of this one page: a view would bring the whole memory along.
      this.write(written, 'INSERT OR REPLACE INTO page VALUES (?, ?, ?)', i, crc, page.slice());
      written.pages++;
    }
    for (const i of old.keys()) {
      if (!sums.has(i)) this.write(written, 'DELETE FROM page WHERE i = ?', i);
    }
    this.write(written, 'INSERT OR REPLACE INTO image VALUES (1, ?, ?, ?, ?, ?, 1)',
               build, memoryBytes, stack, sums.size, Date.now());
    return sums;
  }

  saveHome(machine, written) {
    const old = this.files || new Map(this.sql.exec('SELECT path, kind, size, mtime FROM home WHERE part = 0')
      .toArray().map((file) => [file.path, fileMark(file)]));
    const files = new Map();
    for (const file of HOMES.flatMap((path) => machine.listFiles(path))) {
      const { path, kind, size, mtime } = file;
      files.set(path, fileMark(file));
      if (old.get(path) === fileMark(file)) continue;
      const data = kind === 'f' ? machine.readFile(path) : new Uint8Array(0);
      if (!data) throw new Error('edge: cannot read ' + path);
      this.write(written, 'DELETE FROM home WHERE path = ?', path);
      for (let part = 0; part === 0 || part * PART_BYTES < data.length; part++) {
        this.write(written, 'INSERT INTO home VALUES (?, ?, ?, ?, ?, ?)', path, part, kind, size, mtime,
                   data.slice(part * PART_BYTES, (part + 1) * PART_BYTES));
      }
      written.files++;
    }
    for (const path of old.keys()) {
      if (!files.has(path)) this.write(written, 'DELETE FROM home WHERE path = ?', path);
    }
    return files;
  }

  write(written, query, ...values) {
    written.rows += this.sql.exec(query, ...values).rowsWritten;
  }

  bytes() { return this.sql.databaseSize; }
}

function fileMark({ kind, size, mtime }) {
  // The time of a directory changes with what is in it, which has its own rows.
  return kind === 'd' ? 'd' : `${size} ${mtime}`;
}

