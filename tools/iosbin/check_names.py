#!/usr/bin/env python3
"""check_names.py CACHE j3wifid.c: does every class and method that j3wifid.c replaces or calls for map tiles exist in iOS's shared cache?
Run 211 looked for a method that does not exist and silently changed nothing."""
import mmap, struct, sys
WANT = {"GEOVectorTile": ["initWithTileData:localizationData:tileKey:", "_initWithVMP4:localizationData:tileKey:", "_attachRoadPoints",
                          "_findJunctions", "_findOverpasses", "_trimWhitespace"],
        "_GEOTileDownloadOp": ["connection:didReceiveResponse:", "connection:didFailWithError:", "connectionDidFinishLoading:", "elapsed", "data"],
        "_GEOSimpleTileRequesterScheduler": ["sendNextRequestIfNecessary"]}
f = open(sys.argv[1], "rb"); m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ); src = open(sys.argv[2]).read()
mo, mc, io, ic = struct.unpack_from("<4I", m, 16)
M = [struct.unpack_from("<QQQ", m, mo + 32 * i) for i in range(mc)]
def v2o(v):
    for a, s, o in M:
        if a <= v < a + s:
            return v - a + o
def st(o): return m[o:m.find(b"\0", o)].decode("latin1")
have = {}; ivars = {}
for i in range(ic):
    a, _, _, p = struct.unpack_from("<QQQI", m, io + 32 * i)
    if not st(p).endswith("/GeoServices"):
        continue
    o = v2o(a); q = o + 28
    for _ in range(struct.unpack_from("<I", m, o + 16)[0]):
        c, l = struct.unpack_from("<2I", m, q)
        for k in range(struct.unpack_from("<I", m, q + 48)[0] if c == 1 else 0):
            z = q + 56 + 68 * k
            if m[z:z + 16].rstrip(b"\0") != b"__objc_classlist":
                continue
            va, sz = struct.unpack_from("<2I", m, z + 32)
            for j in range(0, sz, 4):
                r = struct.unpack_from("<I", m, v2o(struct.unpack_from("<I", m, v2o(va) + j)[0]) + 16)[0] & ~3
                iv = struct.unpack_from("<I", m, v2o(r) + 28)[0]
                nm, ml = struct.unpack_from("<2I", m, v2o(r) + 16)
                if iv and st(v2o(nm)) in WANT:
                    for x in range(struct.unpack_from("<I", m, v2o(iv) + 4)[0]):
                        op, inm, ity = struct.unpack_from("<3I", m, v2o(iv) + 8 + 20 * x)
                        ivars[st(v2o(nm)), st(v2o(inm))] = struct.unpack_from("<I", m, v2o(op))[0], st(v2o(ity))
                if ml and st(v2o(nm)) in WANT:
                    b = v2o(ml); n = struct.unpack_from("<I", m, b + 4)[0]
                    have[st(v2o(nm))] = {st(v2o(struct.unpack_from("<I", m, b + 8 + 12 * x)[0])) for x in range(n)}
        q += l
bad = [(c, s) for c in WANT for s in WANT[c] if s not in have.get(c, ()) or '"%s"' % s not in src]
key = ivars.get(("_GEOTileDownloadOp", "_key"), (0, "")); chk = ivars.get(("_GEOTileDownloadOp", "_checksumMethod"), (0, ""))
way = ivars.get(("_GEOSimpleTileRequesterScheduler", "_inProgress"), (0, ""))
if "#define SCHED_BUSY %du" % way[0] not in src or way[1] != '@"NSMutableArray"':
    bad.append(("list", way))
if "#define OP_KEY %du" % key[0] not in src or not key[1].startswith('{_GEOTileKey="z"b6"x"b26"y"b26"type"b6') or "#define OP_CHECK %du" % chk[0] not in src:
    bad.append(("offsets", key, chk))
print("names ok" if not bad else "MISSING %s" % bad)
sys.exit(bool(bad))
