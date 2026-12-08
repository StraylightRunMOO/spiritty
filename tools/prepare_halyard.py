"""Adapt pinned Halyard's immortal arena to caller-owned arenas.

Offsets become pointer-sized addresses. All chunk/node storage uses the rope's
allocator callbacks; an immutable history record owns and releases its arena.
No upstream checkout is modified. No mutable rope operations are used.
"""
import re, sys
from pathlib import Path
s=Path(sys.argv[1]).read_text()
a=s.index('/* ---- Arena (process lifetime)'); b=s.index('/* ---- UTF-8',a)
s=s[:a]+'''static size_t rope__owned_alloc(const rope_config *cfg, size_t n) {
    void *p = cfg->malloc_fn(n, cfg->allocator_udata);
    return p ? (size_t)(uintptr_t)p : (size_t)-1;
}
static inline char *rope__ptr(size_t off) { return (char *)(uintptr_t)off; }

'''+s[b:]
s=s.replace('    _Atomic(uint32_t) ref;', '    rope_config cfg;\n    _Atomic(uint32_t) ref;')
s=s.replace('    atomic_store(&c->ref, 1);','    c->cfg = *cfg;\n    atomic_store(&c->ref, 1);')
s=s.replace('    uint32_t weight, height, count;', '    rope_config cfg;\n    uint32_t weight, height, count;')
a=s.index('/* Node pool */');b=s.index('static rope__node *rope__node_new_leaf',a)
s=s[:a]+'''static rope__node *rope__node_alloc(const rope_config *cfg) {
    return (rope__node *)cfg->malloc_fn(sizeof(rope__node), cfg->allocator_udata);
}

'''+s[b:]
s=s.replace('rope__node *n = rope__node_alloc();','rope__node *n = rope__node_alloc(&c->cfg);',1)
a=s.index('static rope__node *rope__node_new_internal'); s=s[:a]+s[a:].replace('rope__node *n = rope__node_alloc();','rope__node *n = rope__node_alloc(&kids[0]->cfg);',1)
s=s.replace('memset(n, 0, sizeof(*n));\n    n->weight', 'memset(n, 0, sizeof(*n));\n    n->cfg = c->cfg;\n    n->weight',1)
s=s.replace('memset(n, 0, sizeof(*n));\n    n->count', 'memset(n, 0, sizeof(*n));\n    n->cfg = kids[0]->cfg;\n    n->count',1)
s=s.replace('rope__arena_alloc(', 'rope__owned_alloc(cfg, ')
s=s.replace('rope__owned_alloc(cfg, len)', 'rope__owned_alloc(&r->cfg, len)')
a=s.index('void rope_shutdown(void)\n{');b=s.index('/* ---- Capacity',a);s=s[:a]+'void rope_shutdown(void) {}\n\n'+s[b:]
s=re.sub(r'    s->arena_(used|committed)\s*=.*;\n','',s)
a=s.index('#ifdef ROPE_SIMD_NEWLINES',s.index('static rope__chunk *rope__chunk_new'))
b=s.index('    size_t co =',a)
s=s[:a]+'    uint32_t lc = 0; /* binary history record: no text-line queries */\n'+s[b:]
s=s.replace("    for (size_t i = 0, j = 1; i < n; ++i)\n        if (src[i] == '\\n') lt[j++] = (uint32_t)(i + 1);", "")
assert 'rope__arena' not in s
Path(sys.argv[2]).write_text('#if defined(__GNUC__)\n#pragma GCC system_header\n#endif\n'+s)
