"""Make the pinned single-thread scheduler pump return when no CQE is ready.
The worker owns the runtime; all channel operations execute in coroutines.
"""
from pathlib import Path
import sys
s=Path(sys.argv[1]).read_text()
a=s.index('                /* Block until at least one CQE arrives */');b=s.index('\n            }',a)
s=s[:a]+'                break; /* caller polls again; allows stop/outbound commands */'+s[b:]
Path(sys.argv[2]).write_text(s)
