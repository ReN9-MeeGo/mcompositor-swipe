#!/usr/bin/env python3
"""Write objdiff.json; units without a built base object are listed target-only
(objdiff counts them as 0% instead of failing)."""
import json, os
UNITS = ["mswipegestureextension", "mswipeanimation", "mquicklaunchbaranimation", "mdimeffect",
         "mdropshadoweffect", "minputeventtracker", "mswipeparallelanimation"]
units = []
for u in UNITS:
    for n, src in ((u, "src/%s.cpp" % u), ("moc_" + u, "src/%s.h" % u)):
        e = {"name": n, "target_path": "build/target/%s.o" % n, "metadata": {"source_path": src}}
        if os.path.exists("build/base/%s.o" % n):
            e["base_path"] = "build/base/%s.o" % n
        units.append(e)
cfg = {"min_version": "2.0.0", "custom_make": "make", "build_target": False, "build_base": True,
       "watch_patterns": ["*.cpp", "*.h"],
       "options": {"functionRelocDiffs": "data_value", "arm.archVersion": "v7",
                   "arm.unifiedSyntax": True},
       "units": units}
json.dump(cfg, open("objdiff.json", "w"), indent=2)
