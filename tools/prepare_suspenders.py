"""Adapt the pinned e7dd9c5 single-thread scheduler for ESCapade.

Do not upgrade the dependency silently: newer Suspenders revisions have a
different runtime and need a separate integration. Fail on changed anchors.
"""
from pathlib import Path
import sys

def replace_once(source, old, new):
    if source.count(old) != 1:
        raise ValueError(f"unexpected pinned Suspenders source: {old!r}")
    return source.replace(old, new, 1)

def prepare(source):
    # Fix the pinned SysV AMD64 implementation. Naked functions must use
    # basic assembly, with arguments in the ABI-defined rdi/rsi registers.
    # No compiler-generated register moves are safe on the naked stack.
    begin = '#if defined(__x86_64__)\n\n/* Save: rsp, rbx, rbp, r12-r15'
    if source.count(begin) != 1:
        raise ValueError("unexpected x86-64 context-switch section")
    start = source.index(begin)
    end = source.index('#elif defined(__aarch64__)', start)
    x86 = source[start:end]
    x86 = replace_once(x86, 'static void suspenders_cr_exit(void);\n', '')
    x86 = replace_once(x86,
        'void suspenders_ctx_switch(suspenders_ctx_t *old, suspenders_ctx_t *new)',
        'void suspenders_ctx_switch(suspenders_ctx_t *old __attribute__((unused)), '
        'suspenders_ctx_t *new __attribute__((unused)))')
    x86 = replace_once(x86, '        : : "r"(old), "r"(new) : "memory"\n', '')
    if x86.count('%0') != 7 or x86.count('%1') != 7:
        raise ValueError("unexpected context-switch operands")
    x86 = x86.replace('%0', '%rdi').replace('%1', '%rsi').replace('%%', '%')
    # ret enters the trampoline with rsp aligned to 16. Both calls then
    # enter their C callees with rsp % 16 == 8, as required by SysV AMD64.
    x86 = replace_once(x86, '"jmp suspenders_cr_exit\\n\\t"',
                      '"call suspenders_cr_exit\\n\\t"\n        "ud2\\n\\t"')
    x86 = replace_once(x86,
        '*(uintptr_t*)sp = (uintptr_t)suspenders_cr_exit;   /* func return address */',
        '*(uintptr_t*)sp = (uintptr_t)suspenders_ctx_trampoline; /* first ret target */')
    source = source[:start] + x86 + source[end:]

    # Pump must return when no CQE is ready so the dedicated worker can
    # process outbound commands and shutdown requests.
    marker = '                /* Block until at least one CQE arrives */'
    if source.count(marker) != 1:
        raise ValueError("unexpected scheduler wait block")
    a = source.index(marker)
    b = source.index('\n            }', a)
    return source[:a] + '                break; /* caller polls again; allows stop/outbound commands */' + source[b:]

if __name__ == "__main__":
    Path(sys.argv[2]).write_text(prepare(Path(sys.argv[1]).read_text()))
