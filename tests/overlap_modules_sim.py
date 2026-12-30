# Simulacion fiel de SpectrumEditor::resolvedModuleRects (PluginEditor.cpp)
# para verificar: sin solapes, dentro del area, minimos escalados, pin espectrograma.
import random, itertools, sys

def jlimit(lo, hi, v): return max(lo, min(hi, v))

def resolve(rects_in, vis, area, protagonist):
    ax, ay, aw, ah = area
    rects = [list(r) for r in rects_in]
    if aw <= 0 or ah <= 0: return rects, False
    rawW = lambda i: 190.0 if i == 3 else 110.0
    rawH = lambda i: 140.0 if i == 3 else 70.0
    sumW = sum(rawW(i) for i in range(5) if vis[i])
    sumH = sum(rawH(i) for i in range(5) if vis[i])
    sW = aw/sumW if sumW > aw and sumW > 0 else 1.0
    sH = ah/sumH if sumH > ah and sumH > 0 else 1.0
    minW = lambda i: min(rawW(i)*sW, aw)
    minH = lambda i: min(rawH(i)*sH, ah)
    clamped = []
    for i in range(5):
        x,y,w,h = rects[i]
        w = min(aw, max(w, minW(i))); h = min(ah, max(h, minH(i)))
        x = jlimit(ax, max(ax, ax+aw-w), x); y = jlimit(ay, max(ay, ay+ah-h), y)
        rects[i] = [x,y,w,h]; clamped.append(list(rects[i]))
    def inter(p,q):
        return max(0.0, min(p[0]+p[2], q[0]+q[2]) - max(p[0], q[0])), max(0.0, min(p[1]+p[3], q[1]+q[3]) - max(p[1], q[1]))
    def overlaps(p,q):
        iw, ih = inter(p,q); return iw > 1.0 and ih > 1.0
    def tryPlace(victim, other, axis, ladoBajo):
        v = rects[victim]; o = rects[other]; esX = axis == 0
        vLo = v[0] if esX else v[1]; vHi = vLo + (v[2] if esX else v[3])
        oLo = o[0] if esX else o[1]; oHi = oLo + (o[2] if esX else o[3])
        minS = minW(victim) if esX else minH(victim)
        aLo = ax if esX else ay; aHi = (ax+aw) if esX else (ay+ah)
        if ladoBajo:
            nHi = oLo; nLo = min(vLo, nHi-minS)
            if nLo < aLo: nLo = aLo
        else:
            nLo = oHi; nHi = max(vHi, nLo+minS)
            if nHi > aHi: nHi = aHi
        if nHi-nLo < minS: return False
        if abs(nLo-vLo) < 0.01 and abs(nHi-vHi) < 0.01: return False
        if esX: v[0] = nLo; v[2] = nHi-nLo
        else: v[1] = nLo; v[3] = nHi-nLo
        return True
    for _pass in range(16):
        changed = False
        for p in range(5):
            if not vis[p]: continue
            for q in range(p+1, 5):
                if not vis[q]: continue
                rp, rq = rects[p], rects[q]
                if not overlaps(rp, rq): continue
                iw, ih = inter(rp, rq)
                axisSmall = 0 if iw <= ih else 1
                if protagonist == p: first,second = q,p
                elif protagonist == q: first,second = p,q
                else:
                    first,second = q,p
                    if rq[1] > rp[1] and rq[1] < rp[1]+rp[3]: first,second = q,p
                    elif rp[1] > rq[1] and rp[1] < rq[1]+rq[3]: first,second = p,q
                    elif rq[0] > rp[0] and rq[0] < rp[0]+rp[2]: first,second = q,p
                    elif rp[0] > rq[0] and rp[0] < rq[0]+rq[2]: first,second = p,q
                if protagonist != 4:
                    if p == 4: first,second = q,p
                    elif q == 4: first,second = p,q
                def ladoNatural(victim, other, axis):
                    v, o = rects[victim], rects[other]
                    if axis == 0: return (v[0]+v[2]/2) <= (o[0]+o[2]/2)
                    return (v[1]+v[3]/2) <= (o[1]+o[3]/2)
                done = False
                for victim in (first, second):
                    if done: break
                    if victim == 4 and protagonist != 4: continue
                    other = q if victim == p else p
                    for axis in (axisSmall, 1-axisSmall):
                        if done: break
                        lado = ladoNatural(victim, other, axis)
                        done = tryPlace(victim, other, axis, lado) or tryPlace(victim, other, axis, not lado)
                if done: changed = True
        if not changed: break
    fell_back = False
    anyOv = any(vis[p] and vis[q] and overlaps(rects[p], rects[q]) for p in range(5) for q in range(p+1,5))
    if anyOv:
        fell_back = True
        pinned = False
        # fallback anclado: espectrograma fijo, demas en franjas libres
        if vis[4] and protagonist != 4:
            sp = rects[4]
            strips = [
                (ax, ay, aw, max(0.0, sp[1]-ay)),
                (ax, sp[1]+sp[3], aw, max(0.0, ay+ah-(sp[1]+sp[3]))),
                (ax, sp[1], max(0.0, sp[0]-ax), sp[3]),
                (sp[0]+sp[2], sp[1], max(0.0, ax+aw-(sp[0]+sp[2])), sp[3]),
            ]
            areas = [st[2]*st[3] for st in strips]
            best = max(range(4), key=lambda k: areas[k])
            if areas[best] > 0:
                stripOf = [-1]*5; counts = [0]*4; placed = [0]*4; desH = [0.0]*4
                for i in range(5):
                    if i == 4 or not vis[i]: continue
                    cx, cy = rects[i][0]+rects[i][2]/2, rects[i][1]+rects[i][3]/2
                    if cy < sp[1]: si = 0
                    elif cy > sp[1]+sp[3]: si = 1
                    elif cx < sp[0]: si = 2
                    elif cx > sp[0]+sp[2]: si = 3
                    else: si = best
                    if strips[si][2] <= 0 or strips[si][3] <= 0: si = best
                    stripOf[i] = si; counts[si] += 1; desH[si] += rects[i][3]
                placedY = [st[1] for st in strips]
                for i in range(5):
                    si = stripOf[i]
                    if si < 0: continue
                    st = strips[si]
                    if placed[si]+1 >= counts[si]:
                        hh = max(0.0, st[1]+st[3]-placedY[si])
                    elif desH[si] > 0:
                        hh = rects[i][3]/desH[si]*st[3]
                    else:
                        hh = st[3]/max(1, counts[si])
                    rects[i] = [st[0], placedY[si], st[2], hh]
                    placedY[si] += hh; placed[si] += 1
                pinned = True
        if not pinned:
            sumBase = sum(minH(i) for i in range(5) if vis[i])
            sumExtra = sum(max(0.0, rects[i][3]-minH(i)) for i in range(5) if vis[i])
            frac = max(0.0, ah-sumBase)/sumExtra if sumExtra > 0 else 0.0
            yy = ay; lastVis = max(i for i in range(5) if vis[i])
            for i in range(5):
                if not vis[i]: continue
                hh = minH(i) + max(0.0, rects[i][3]-minH(i))*frac
                if i == lastVis: hh = max(minH(i), ay+ah-yy)
                rects[i] = [ax, yy, aw, hh]; yy += hh
    return rects, fell_back

def check(rects, vis, area, tag):
    ax, ay, aw, ah = area
    errs = []
    for i in range(5):
        if not vis[i]: continue
        x,y,w,h = rects[i]
        if x < ax-0.02 or y < ay-0.02 or x+w > ax+aw+0.02 or y+h > ay+ah+0.02:
            errs.append(f"{tag}: mod{i} fuera del area {rects[i]}")
        # solape
    for p in range(5):
        if not vis[p]: continue
        for q in range(p+1,5):
            if not vis[q]: continue
            iw = min(rects[p][0]+rects[p][2], rects[q][0]+rects[q][2]) - max(rects[p][0], rects[q][0])
            ih = min(rects[p][1]+rects[p][3], rects[q][1]+rects[q][3]) - max(rects[p][1], rects[q][1])
            if iw > 1.0 and ih > 1.0:
                errs.append(f"{tag}: solape {p}-{q} iw={iw:.1f} ih={ih:.1f}")
    return errs

random.seed(12345)
AREAS = [(54,76,650,536),(54,42,650,570),(54,76,890,666),(54,42,1646,1086),(54,76,650,280),(54,42,300,250),(54,76,1200,300),(54,76,1100,900)]
HEIGHTS = [200.0,200.0,280.0,360.0,260.0]
def default_stack(vis, area):
    s = sum(HEIGHTS[i] for i in range(5) if vis[i]) or 1.0
    rects = [(0,0,0,0)]*5; y = 0.0
    for i in range(5):
        if vis[i]:
            hh = HEIGHTS[i]/s*area[3]; rects[i] = (area[0], area[1]+y, area[2], hh); y += hh
    return rects

TEMPLATES = [
 ([False,False,False,True,False], {3:(0,0,1,1)}),
 ([False,False,True,True,False], {3:(0,0,1,.66),2:(0,.66,1,.34)}),
 ([False,False,True,True,False], {3:(0,0,.62,1),2:(.62,0,.38,1)}),
 ([True,False,True,True,False], {3:(0,0,1,.54),0:(0,.54,1,.19),2:(0,.73,1,.27)}),
 ([True,True,True,True,False], {3:(0,0,.6,1),0:(.6,0,.4,.33),2:(.6,.33,.4,.34),1:(.6,.67,.4,.33)}),
 ([True,True,True,True,True], {0:(0,0,1,.18),1:(0,.18,1,.18),2:(0,.36,1,.27),4:(0,.63,1,.17),3:(0,.80,1,.20)}),
]

fails = []; total = 0; fallbacks = 0; pin_violations = 0
CAT = {}
def run_case(rects_in, vis, area, protagonist, tag):
    global total, fallbacks, pin_violations
    total += 1
    out, fb = resolve(rects_in, vis, area, protagonist)
    cat = tag.split(' ')[0]
    if cat.startswith('rand'): cat = 'rand'
    a,b = CAT.get(cat,(0,0)); CAT[cat] = (a+1, b+(1 if fb else 0))
    if fb: fallbacks += 1
    errs = check(out, vis, area, tag)
    fails.extend(errs)
    # pin: espectrograma visible y protagonista != 4 y sin fallback -> rect == clamp entrada
    # pin estricto salvo cuando el espectrograma llena toda el area (sin franjas libres)
    _sp_area = None
    if vis[4] and protagonist != 4:
        ax, ay, aw, ah = area
        x,y,w,h = rects_in[4]
        sumW = sum((190.0 if i==3 else 110.0) for i in range(5) if vis[i]); sumH = sum((140.0 if i==3 else 70.0) for i in range(5) if vis[i])
        sW = aw/sumW if sumW > aw else 1.0; sH = ah/sumH if sumH > ah else 1.0
        w2 = min(aw, max(w, min(190.0 if False else 110.0*sW, aw))); h2 = min(ah, max(h, min(70.0*sH, ah)))
        x2 = jlimit(ax, max(ax, ax+aw-w2), x); y2 = jlimit(ay, max(ay, ay+ah-h2), y)
        fills_area = w2 >= aw - 0.01 and h2 >= ah - 0.01
        if not fills_area and any(abs(a-b) > 0.05 for a,b in zip(out[4], [x2,y2,w2,h2])):
            pin_violations += 1
            fails.append(f"{tag}: PIN spectro movido {rects_in[4]} -> {out[4]} (clamp {[x2,y2,w2,h2]})")

for vis_bits in range(32):
    vis = [bool(vis_bits>>i & 1) for i in range(5)]
    if not any(vis): continue
    for area in AREAS:
        for protagonist in [-1]+[i for i in range(5) if vis[i]]:
            rects = default_stack(vis, area)
            run_case(rects, vis, area, protagonist, f"stack vis={vis} area={area[2]}x{area[3]} prot={protagonist}")
# plantillas
for ti,(vis,rmap) in enumerate(TEMPLATES):
    for area in AREAS:
        rects = [(area[0],area[1],1,1)]*5
        for i,(x,y,w,h) in rmap.items():
            rects[i] = (area[0]+x*area[2], area[1]+y*area[3], w*area[2], h*area[3])
        for protagonist in [-1]+[i for i in range(5) if vis[i]]:
            run_case(rects, vis, area, protagonist, f"tpl{ti} area={area[2]}x{area[3]} prot={protagonist}")
# adversarios: todo el mismo rect / anidados
for vis_bits in range(1,32):
    vis = [bool(vis_bits>>i & 1) for i in range(5)]
    for area in AREAS:
        full = [(area[0],area[1],area[2],area[3])]*5
        nested = [(area[0]+i*13, area[1]+i*11, max(60,area[2]-(5-i)*120), max(50,area[3]-(5-i)*90)) for i in range(5)]
        for rects,tagc in [(full,'full'),(nested,'nested')]:
            for protagonist in [-1,0,2,3,4]:
                run_case(rects, vis, area, protagonist, f"{tagc} vis={vis_bits:05b} area={area[2]}x{area[3]} prot={protagonist}")
# aleatorios
for trial in range(3000):
    vis_bits = random.randint(1,31); vis = [bool(vis_bits>>i & 1) for i in range(5)]
    area = random.choice(AREAS) if trial % 3 else (54, 76, random.randint(250,1800), random.randint(200,1200))
    rects = []
    for i in range(5):
        w = random.uniform(40, area[2]*1.1); h = random.uniform(30, area[3]*1.1)
        x = area[0] + random.uniform(-60, area[2]); y = area[1] + random.uniform(-60, area[3])
        rects.append((x,y,w,h))
    protagonist = random.choice([-1]+[i for i in range(5) if vis[i]])
    run_case(rects, vis, area, protagonist, f"rand{trial} prot={protagonist}")

print("por categoria:", CAT)
print(f"casos={total} fallbacks={fallbacks} pin_violations={pin_violations} errores={len(fails)}")
for f in fails[:25]: print(" FALLO:", f)
sys.exit(1 if fails else 0)
