"""Select the cached lookup only for loaded translated modules."""
from pathlib import Path
import sys

old = "return find_in(modules[i]->funcs, modules[i]->nfuncs, address);"
text = Path(sys.argv[1]).read_text()
if text.count(old) != 1:
    raise ValueError("Unexpected translated module lookup")
Path(sys.argv[2]).write_text('#include "sm_func_cache.h"\n' +
                             text.replace(old,old.replace("find_in","sm_find_cached")))
