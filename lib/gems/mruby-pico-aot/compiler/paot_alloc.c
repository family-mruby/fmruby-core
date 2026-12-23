/*
 * A place for every register of the IR: first which are needed where, then the
 * CPU's registers to those that save the most reads and writes, counted by how
 * often each instruction seems to run. A cell has one place for the whole
 * method, and two cells share one when no instruction needs both after it. So
 * the many short-lived temporaries fit between the long-lived ones, and a
 * backend never moves anything around.
 */
#include "paot_mach.h"

/* ---- what an instruction reads ------------------------------------------- */

static void use(paot_mach *m, paot_opnd a, int parts)
{
    if (a & PAOT_K) return;
    paot_use *u = &m->uses[m->nuses++];
    u->reg = (int32_t)a;
    u->parts = (uint8_t)(m->f->regs.v[a].type == PAOT_I64 ? parts : parts & (PAOT_LO | PAOT_RARE));
}

/* into m->uses. high: the high word of d is needed */
static void uses_of(paot_mach *m, const paot_ins *i, bool high)
{
    const paot_func *f = m->f;
    int all = PAOT_LO | PAOT_HI, w = i->w == PAOT_I64 ? all : PAOT_LO, d = high ? all : PAOT_LO;
    int calls = m->set->calls(f, i);
    m->nuses = 0;
    if (calls) use(m, (paot_opnd)m->fns, calls == PAOT_CALLS ? PAOT_LO : PAOT_LO | PAOT_RARE);
    /* every way through the code passes one of these: ctx is always there */
    if (i->op == IR_CALL || i->op == IR_RET) use(m, (paot_opnd)m->ctx, PAOT_LO);
    else if (i->site > 0 || i->op == IR_JMP) use(m, (paot_opnd)m->ctx, PAOT_LO | PAOT_RARE);
    switch ((paot_op)i->op) {
    case IR_NOP: case IR_LABEL: case IR_JMP: case IR_LEN: break;
    case IR_MOV: case IR_NOT: use(m, i->a, d); break;
    case IR_ADD: case IR_SUB: case IR_MUL: case IR_AND: case IR_OR: case IR_XOR:
        use(m, i->a, d);
        use(m, i->b, d);
        break;
    case IR_SHL: use(m, i->a, d); use(m, i->b, PAOT_LO); break;
    case IR_SHR: use(m, i->a, w); use(m, i->b, PAOT_LO); break;
    case IR_CHK:
        use(m, i->a, all);
        if (i->flags & IR_SUM) use(m, i->b, all | PAOT_RARE);
        break;
    case IR_ZCK: case IR_ABS: case IR_I2F: use(m, i->a, w); break;
    case IR_ADDT: case IR_SUBT: case IR_MULT: case IR_DIV: case IR_DIVT: case IR_MOD:
    case IR_CMP: case IR_BCT: case IR_BCF:
        use(m, i->a, w);
        use(m, i->b, w);
        break;
    case IR_SHLT: case IR_SHRT: case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: case IR_FMOD:
        use(m, i->a, all);
        use(m, i->b, all);
        break;
    case IR_BRT: case IR_BRF: case IR_FNEG: case IR_FABS: case IR_SQRT: case IR_F2I:
        use(m, i->a, PAOT_LO);
        break;
    case IR_IDX: use(m, i->a, w); use(m, i->b, PAOT_LO); break;
    case IR_LD: use(m, i->a, PAOT_LO); use(m, i->b, all | PAOT_RARE); break;
    case IR_ST: use(m, i->a, PAOT_LO); use(m, i->b, f->arefs.v[i->x].type == PAOT_AI64 ? all : PAOT_LO); break;
    case IR_SCAN: use(m, (paot_opnd)m->ptr[i->x], PAOT_LO); use(m, m->len[i->x], PAOT_LO); break;
    case IR_CALL: {
        const paot_func *g = m->u->funcs[i->x];
        for (uint32_t k = 0; k < i->b; k++) {
            paot_opnd a = f->args.v[i->a + k];
            if (g->params[k].type >= PAOT_AI32) {
                use(m, (paot_opnd)m->ptr[a], PAOT_LO);
                use(m, m->len[a], PAOT_LO);
            } else {
                use(m, a, g->params[k].type == PAOT_I64 ? all : PAOT_LO);
            }
        }
        for (int32_t k = 0; k < f->shadows.n; k++)
            if (paot_call_flush(g, &f->shadows.v[k])) use(m, (paot_opnd)f->shadows.v[k].reg, all);
        break;
    }
    case IR_POLL: use(m, (paot_opnd)m->stop, PAOT_LO); break;
    case IR_RET:
        for (int32_t k = 0; k < f->shadows.n; k++)
            if (f->shadows.v[k].written) use(m, (paot_opnd)f->shadows.v[k].reg, all);
        if (i->flags & IR_HASV) use(m, i->a, all);
        break;
    }
}

/* Nothing but d comes of it */
static bool pure(const paot_mach *m, const paot_ins *i)
{
    switch (i->op) {
    case IR_MOV: case IR_ADD: case IR_SUB: case IR_MUL: case IR_DIV: case IR_MOD: case IR_AND: case IR_OR:
    case IR_XOR: case IR_NOT: case IR_SHL: case IR_SHR: case IR_ABS: case IR_CMP: case IR_LEN:
    case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: case IR_FMOD: case IR_FNEG: case IR_FABS:
    case IR_I2F: case IR_SCAN: return true;
    case IR_LD: {
        const paot_aref *a = &m->f->arefs.v[i->x];
        return (i->flags & IR_ELEM) || a->kind == AR_CONST || a->type == PAOT_STR;
    }
    default: return false;
    }
}

static void set_bit(uint32_t *v, int32_t i) { v[i >> 5] |= 1u << (i & 31); }
static void clear_bit(uint32_t *v, int32_t i) { v[i >> 5] &= ~(1u << (i & 31)); }
static bool bit(const uint32_t *v, int32_t i) { return v[i >> 5] >> (i & 31) & 1; }

/* now: what is needed after instruction i -> before it. False when i is not
 * needed at all */
static bool step_back(paot_mach *m, const paot_ins *i, uint32_t *now)
{
    bool high = false;
    if (i->d >= 0) {
        int32_t c = m->cell[i->d];
        bool wide = m->f->regs.v[i->d].type == PAOT_I64;
        high = wide && bit(now, c + 1);
        if (!high && !bit(now, c) && pure(m, i)) return false;
        clear_bit(now, c);
        if (wide) clear_bit(now, c + 1);
    }
    if (i->op == IR_CALL) {
        for (int32_t k = 0; k < m->f->shadows.n; k++) {
            const paot_shadow *h = &m->f->shadows.v[k];
            if (!paot_call_reload(m->u->funcs[i->x], h)) continue;
            clear_bit(now, m->cell[h->reg]);
            if (m->f->regs.v[h->reg].type == PAOT_I64) clear_bit(now, m->cell[h->reg] + 1);
        }
    }
    uses_of(m, i, high);
    for (int32_t k = 0; k < m->nuses; k++) {
        int32_t c = m->cell[m->uses[k].reg];
        if (m->uses[k].parts & PAOT_LO) set_bit(now, c);
        if (m->uses[k].parts & PAOT_HI) set_bit(now, c + 1);
    }
    return true;
}

static bool branches(int op) { return op == IR_JMP || op == IR_BRT || op == IR_BRF || op == IR_BCT || op == IR_BCF; }

/* m->live, and what is not needed becomes IR_NOP. Labels keep what is needed
 * at them; passes from the end until nothing is added. */
static void liveness(paot_mach *m)
{
    paot_func *f = m->f;
    int32_t words = (m->ncells >> 5) + 1, n = f->ins.n;
    uint32_t *at = paot_new(m->c, (size_t)f->nlabels * (size_t)words * sizeof *at);
    uint32_t *now = paot_new(m->c, (size_t)words * sizeof *now);
    m->row = (n >> 5) + 1;
    m->live = paot_new(m->c, (size_t)m->ncells * (size_t)m->row * sizeof *m->live);
    for (bool last = false, more = true; more || !last;) {
        last = !more;
        more = false;
        memset(now, 0, (size_t)words * sizeof *now);
        for (int32_t j = n - 1; j >= 0; j--) {
            paot_ins *i = &f->ins.v[j];
            if (i->op == IR_JMP || i->op == IR_RET) memset(now, 0, (size_t)words * sizeof *now);
            if (branches(i->op))
                for (int32_t k = 0; k < words; k++) now[k] |= at[i->x * words + k];
            if (last) {
                for (int32_t k = 0; k < m->ncells; k++)
                    if (bit(now, k)) set_bit(m->live + k * m->row, j);
            }
            if (!step_back(m, i, now) && last) i->op = IR_NOP;
            if (i->op != IR_LABEL) continue;
            for (int32_t k = 0; k < words; k++) {
                if (now[k] & ~at[i->x * words + k]) more = true;
                at[i->x * words + k] |= now[k];
            }
        }
    }
    for (int32_t k = 0; k < m->ncells; k++)
        if (bit(now, k)) set_bit(m->live + k * m->row, n);
    paot_drop(m->c, at);
    paot_drop(m->c, now);
}

/* ---- how often an instruction runs --------------------------------------- */

static void frequencies(paot_mach *m)
{
    const paot_func *f = m->f;
    int32_t n = f->ins.n;
    uint8_t *warm = paot_new(m->c, (size_t)f->nlabels);     /* reached by more than cold branches */
    m->freq = paot_new(m->c, (size_t)n * sizeof *m->freq);
    bool on = true;
    for (int32_t j = 0; j < n; j++) {
        const paot_ins *i = &f->ins.v[j];
        if (i->op == IR_LABEL) on |= warm[i->x] != 0;
        m->freq[j] = on ? 64 : 1;
        if (on && branches(i->op) && !(i->flags & IR_COLD)) warm[i->x] = 1;
        if (i->op == IR_JMP || i->op == IR_RET) on = false;
    }
    for (int32_t j = 0; j < n; j++) {
        const paot_ins *i = &f->ins.v[j];
        if (i->op != IR_JMP || m->at[i->x] > j) continue;
        bool sure = false;       /* the copy without checks of elements: it does most of the work */
        for (int32_t k = m->at[i->x]; k <= j; k++) sure |= (f->ins.v[k].flags & IR_ELEM) != 0;
        for (int32_t k = m->at[i->x]; k <= j; k++)
            if (m->freq[k] < 1u << 22) m->freq[k] *= sure ? 32 : 8;
    }
}

/* ---- places -------------------------------------------------------------- */

typedef struct {
    uint64_t cost;               /* reads and writes, by frequency */
    int32_t length;              /* instructions it is needed after */
    int32_t friend[2];           /* a cell it is moved from or to, + 1 */
    uint8_t across;              /* a call */
} wish;

static void befriend(wish *w, int32_t a, int32_t b)
{
    w[a].friend[w[a].friend[0] != 0] = b + 1;
    w[b].friend[w[b].friend[0] != 0] = a + 1;
}

static bool before(const wish *w, int32_t a, int32_t b)
{
    if (w[a].cost != w[b].cost) return w[a].cost > w[b].cost;
    if (w[a].length != w[b].length) return w[a].length > w[b].length;
    return a < b;
}

static void shell_sort(const wish *w, int32_t *v, int32_t n)
{
    int32_t gap = 1;
    while (gap < n / 3) gap = gap * 3 + 1;
    for (; gap > 0; gap /= 3) {
        for (int32_t i = gap; i < n; i++) {
            int32_t t = v[i], j = i;
            for (; j >= gap && before(w, t, v[j - gap]); j -= gap) v[j] = v[j - gap];
            v[j] = t;
        }
    }
}

static wish *wishes(paot_mach *m)
{
    const paot_func *f = m->f;
    wish *w = paot_new(m->c, (size_t)m->ncells * sizeof *w);
    for (int32_t j = 0; j < f->ins.n; j++) {
        const paot_ins *i = &f->ins.v[j];
        if (i->op == IR_NOP) continue;
        uses_of(m, i, paot_needed(m, i->d, PAOT_HI, j));
        for (int32_t k = 0; k < m->nuses; k++) {
            int32_t c = m->cell[m->uses[k].reg];
            if (m->uses[k].parts & PAOT_RARE) continue;
            if (m->uses[k].parts & PAOT_LO) w[c].cost += m->freq[j];
            if (m->uses[k].parts & PAOT_HI) w[c + 1].cost += m->freq[j];
        }
        if (i->d < 0) continue;
        int32_t d = m->cell[i->d];
        w[d].cost += m->freq[j];
        if (f->regs.v[i->d].type == PAOT_I64) w[d + 1].cost += m->freq[j];
        if ((i->op == IR_MOV || i->op == IR_CHK || i->op == IR_IDX) && !(i->a & PAOT_K) && i->a != (paot_opnd)i->d) {
            befriend(w, d, m->cell[i->a]);
            if (f->regs.v[i->d].type == PAOT_I64 && f->regs.v[i->a].type == PAOT_I64) befriend(w, d + 1, m->cell[i->a] + 1);
        }
    }
    for (int32_t c = 0; c < m->ncells; c++) {
        const uint32_t *l = m->live + c * m->row;
        for (int32_t k = 0; k < m->row; k++)
            for (uint32_t v = l[k]; v; v &= v - 1) w[c].length++;
    }
    for (int32_t j = 0; j < f->ins.n; j++) {
        const paot_ins *i = &f->ins.v[j];
        if (i->op != IR_CALL && (i->op == IR_NOP || m->set->calls(f, i) != PAOT_CALLS)) continue;
        for (int32_t r = 0; r < f->regs.n; r++) {
            bool made = r == i->d;
            for (int32_t k = 0; i->op == IR_CALL && k < f->shadows.n; k++)
                made |= f->shadows.v[k].reg == r && paot_call_reload(m->u->funcs[i->x], &f->shadows.v[k]);
            if (made) continue;
            for (int32_t c = m->cell[r]; c <= m->cell[r] + (f->regs.v[r].type == PAOT_I64); c++)
                if (paot_live_at(m, c, j)) w[c].across = 1;
        }
    }
    return w;
}

static bool is_free(const uint32_t *busy, const uint32_t *l, int32_t row)
{
    for (int32_t k = 0; k < row; k++)
        if (busy[k] & l[k]) return false;
    return true;
}

static void places(paot_mach *m)
{
    const paot_regset *set = m->set;
    wish *w = wishes(m);
    int32_t *order = paot_new(m->c, (size_t)m->ncells * sizeof *order), n = 0;
    for (int32_t c = 0; c < m->ncells; c++) {
        m->place[c] = PAOT_NO_PLACE;
        if (w[c].length) order[n++] = c;
    }
    shell_sort(w, order, n);
    uint8_t *is_float = paot_new(m->c, (size_t)m->ncells);
    for (int32_t r = 0; r < m->f->regs.n; r++) is_float[m->cell[r]] = m->f->regs.v[r].type == PAOT_F32;
    size_t row = (size_t)m->row * sizeof(uint32_t);
    uint32_t *busy = paot_new(m->c, PAOT_IN_FRAME * row);
    PAOT_VEC(uint32_t *) frame = { NULL, 0, 0 };
    for (int32_t k = 0; k < n; k++) {
        int32_t c = order[k], at = PAOT_NO_PLACE;
        const uint32_t *l = m->live + c * m->row;
        int32_t most = (m->c->flags & PAOT_FEW_REGS) ? 3 : set->n[is_float[c]];
        for (int32_t j = -2; j < most && at < 0; j++) {
            int32_t r;
            if (j < 0) {
                int32_t o = w[c].friend[j + 2];
                r = o ? m->place[o - 1] : -1;
                if (r < 0 || r >= PAOT_IN_FRAME) continue;
            } else {
                r = set->order[is_float[c]][j];
            }
            if (w[c].across && !(set->kept >> r & 1)) continue;
            if (is_free(busy + r * m->row, l, m->row)) at = r;
        }
        uint32_t *b = at >= 0 ? busy + at * m->row : NULL;
        for (int32_t j = 0; !b; j++) {
            if (j == frame.n) *PUSH(m->c, frame) = paot_new(m->c, row);
            if (!is_free(frame.v[j], l, m->row)) continue;
            b = frame.v[j];
            at = PAOT_IN_FRAME + j;
        }
        for (int32_t j = 0; j < m->row; j++) b[j] |= l[j];
        m->place[c] = (int16_t)at;
    }
    m->frame_words = frame.n;
    paot_drop(m->c, w);
    paot_drop(m->c, order);
    paot_drop(m->c, is_float);
    paot_drop(m->c, busy);
}

void paot_allocate(paot_mach *m, const paot_regset *set)
{
    paot_func *f = m->f;
    m->set = set;
    m->cell = paot_new(m->c, (size_t)f->regs.n * sizeof *m->cell);
    m->ncells = 0;
    for (int32_t r = 0; r < f->regs.n; r++) {
        m->cell[r] = m->ncells;
        m->ncells += f->regs.v[r].type == PAOT_I64 ? 2 : 1;
    }
    m->place = paot_new(m->c, (size_t)m->ncells * sizeof *m->place);
    int32_t most = 0;
    for (int32_t j = 0; j < f->ins.n; j++)
        if (f->ins.v[j].op == IR_CALL && (int32_t)f->ins.v[j].b > most) most = (int32_t)f->ins.v[j].b;
    m->uses = paot_new(m->c, (size_t)(2 * most + f->shadows.n + 5) * sizeof *m->uses);
    liveness(m);
    frequencies(m);
    places(m);
}
