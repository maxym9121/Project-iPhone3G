/* Optional host callbacks for Unicorn 2.x. Identical categories to Meter. */
#include <stdint.h>
typedef uint64_t U;
typedef struct {
    int (*read_reg)(void *, int, void *);
    int (*stop)(void *);
    const unsigned char *conds, *pred;
    const U *ranges;
    U limit, cpsr, write, end, arg_bytes, nr, error, address, hooks, passed, mem[12];
} State;

static void reject(void *uc, State *s, U address) {
    s->error = 1;
    s->address = address;
    s->stop(uc);
}

void on_code(void *uc, U pc, uint32_t size, State *s) {
    uint32_t flags;
    if (size != 4 || pc >= s->limit || s->conds[pc] >= 16 ||
        s->read_reg(uc, s->cpsr, &flags) || (flags & 32)) {
        reject(uc, s, pc);
        return;
    }
    s->hooks++;
    s->passed += s->pred[s->conds[pc]*16 + (flags >> 28)];
}

void on_memory(void *uc, int type, U addr, int size, int64_t value, State *s) {
    (void)value;
    U hi = addr + size;
    unsigned wr = type == s->write, index = 4;
    if (!((addr >= s->end-65536 && hi <= s->end) ||
          (addr >= s->end && hi <= s->end+s->arg_bytes))) {
        const U *r = s->ranges;
        U i;
        for (i=0; i<s->nr; i++, r+=4)
            if (addr >= r[0] && hi <= r[1] && (!wr || r[2])) break;
        if (i == s->nr) {
            reject(uc, s, addr);
            return;
        }
        index = r[3];
    }
    index += 2*wr;
    s->mem[index]++;
    s->mem[index+1] += size;
}
