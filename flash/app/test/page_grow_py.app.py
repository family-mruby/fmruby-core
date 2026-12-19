# Holds more than one page of its pool (doc/vm_mem_pages P3), the MicroPython
# counterpart of page_grow.app.rb: every step keeps a 32 KB bytes object and
# 64 small strings and throws as much away, until it holds TARGET_KB. On a
# build with paged app pools (Modern, the simulation) the GC heap grows by an
# area when a collection cannot make room, and the pool by a page when it has
# no room for the area; the log shows both:
#   fmrb_mp: [Page Grow Py] GC heap grew by 512 KB
#   MEMPOOL: Pool 5 grew by page 7 (holds 8,7, ...)
# Killing the app gives every page back:
#   MEMPOOL: Pool 5 gave back pages 8,7,...
# Where pools do not grow (Retro), it ends with MemoryError.

TARGET_KB = 4096
BIG = 32 * 1024


class PageGrowPy(FmrbApp):
    def __init__(self):
        super().__init__()
        self.kept = []
        self.small = []
        self.held = 0
        self.step = 0

    def on_create(self):
        Log.info("page_grow_py: start, target " + str(TARGET_KB) + " KB")

    def on_update(self):
        if self.held < TARGET_KB * 1024:
            self.step += 1
            self.kept.append(bytes([97 + (self.step % 26)]) * BIG)
            junk = b"z" * BIG
            for i in range(64):
                self.small.append("s" + str(self.step) + "-" + str(i))
            self.held += BIG
            if self.step % 16 == 0 or self.held >= TARGET_KB * 1024:
                Log.info("page_grow_py: held " + str(self.held // 1024) + " KB (" +
                         str(len(self.kept)) + " big, " + str(len(self.small)) + " small)")
            if self.held >= TARGET_KB * 1024:
                self.check()
        self.clear_user_area(FmrbGfx.WHITE)
        self.gfx.draw_text(8, 8, "held " + str(self.held // 1024) + " KB", FmrbGfx.BLACK)
        self.gfx.present()
        return 50

    # Every kept bytes object still holds what was written into it.
    def check(self):
        bad = 0
        for i in range(len(self.kept)):
            want = 97 + ((i + 1) % 26)
            s = self.kept[i]
            if len(s) != BIG or s[0] != want or s[BIG - 1] != want:
                bad += 1
        Log.info("page_grow_py: holding " + str(self.held // 1024) + " KB, check " +
                 ("ok" if bad == 0 else str(bad) + " bad"))


PageGrowPy().start()
