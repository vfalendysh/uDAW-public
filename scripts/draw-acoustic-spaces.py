"""Rebuild the Acoustic Spaces diagrams and their projected wave routes."""
import math
import re
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
TILE = (600, 204)
EDGE, DETAIL = "#a5cdb5", "#639487"
FLOOR, BACK, SIDE, CAP = "#1c302a", "#293e34", "#22382f", "#33483b"


class Drawing:
    """Project geometry onto an oblique engineering drawing, preserving circles in elevation."""

    def __init__(self):
        self.shapes = []
        self.wave_route = []
        self.project_point = lambda x, y, z: (x + .58*y, .14*x - .46*y - z)

    def project(self, points):
        return [self.project_point(x, y, z) for x, y, z in points]

    def path(self, points, colour=EDGE, fill=None, width=1):
        self.shapes.append((self.project(points), colour, fill, width))

    def box(self, x, y, z, w, d, h):
        a, b, c, f = (x,y,z), (x+w,y,z), (x+w,y+d,z), (x,y+d,z)
        A, B, C, F = [(u,v,k+h) for u,v,k in (a,b,c,f)]
        self.path([a,b,B,A], EDGE, SIDE)
        self.path([b,c,C,B], DETAIL, BACK)
        self.path([A,B,C,F], EDGE, CAP)

    def room(self, w=10, d=5, h=3):
        self.path([(0,0,0),(w,0,0),(w,d,0),(0,d,0)], EDGE, FLOOR)
        for i in range(1,int(w)):
            self.path([(i,0,0),(i,d,0)],DETAIL,width=.55)
        self.path([(0,0,0),(0,d,0),(0,d,h),(0,0,h)], EDGE,SIDE)
        self.path([(0,d,0),(w,d,0),(w,d,h),(0,d,h)], EDGE,BACK)

    def ring(self,x,y,z,rx,ry,colour=EDGE):
        self.path([(x+rx*math.cos(i*math.tau/60), y+ry*math.sin(i*math.tau/60), z) for i in range(61)],colour)

    def cylinder(self,x,y,z,r,h):
        self.ring(x,y,z,r,r,DETAIL)
        for i in range(12):
            a=math.tau*i/12
            self.path([(x+r*math.cos(a),y+r*math.sin(a),k) for k in (z,z+h)],DETAIL,width=.65)
        self.ring(x,y,z+h,r,r)

    def arch(self,x,y,width,height):
        self.path([(x,y+width*i/32, height*math.sin(math.pi*i/32)**.65) for i in range(33)])

    def ray(self,points):
        self.wave_route = self.project(points)

    def fit(self):
        points=[p for path,*_ in self.shapes for p in path] + self.wave_route
        xs,ys=zip(*points)
        scale=min((TILE[0]-28)/(max(xs)-min(xs)),(TILE[1]-14)/(max(ys)-min(ys)))
        cx,cy=(max(xs)+min(xs))/2,(max(ys)+min(ys))/2
        return scale, cx, cy

    def normalized_wave_route(self):
        scale, cx, cy = self.fit()
        return [(.5 + (x-cx)*scale/TILE[0], .5 + (y-cy)*scale/TILE[1])
                for x, y in self.wave_route]

    def render(self):
        scale, cx, cy = self.fit()
        image=Image.new("RGBA",(TILE[0]*2,TILE[1]*2))
        draw=ImageDraw.Draw(image)
        for path,colour,fill,width in self.shapes:
            p=[(round((TILE[0]/2+(x-cx)*scale)*2),round((TILE[1]/2+(y-cy)*scale)*2)) for x,y in path]
            if fill:
                draw.polygon(p,fill=fill)
                p.append(p[0])
            draw.line(p,fill=colour,width=max(1,round(width*2)),joint="curve")
        return image.resize(TILE,Image.Resampling.LANCZOS)


# Each room has a footprint, a wall material and a distinctive fitting, in drawing units.
ROOMS = {
    "Silent Room": (8,4,2.8,"foam","absorbers"),
    "Tiled Bathroom": (7,4,3,"tile","bath"),
    "Silk Booth": (6,3,3,"fabric","mic"),
    "Nearfield Alcove": (7,3,2.5,"plain","speakers"),
    "Curtained Corner": (7,4,3.5,"curtain","rail"),
    "Padded Cabinet": (5,3,2,"foam","driver"),
    "Dry Rehearsal Booth": (7,4,3,"slats","mic"),
    "Paper Panels": (8,3,2.4,"plain","screens"),
    "Glass Nook": (6,4,3,"glass","ledge"),
    "Closet Door": (6,3,3,"plain","door"),
    "Rattan Screen": (8,3,2.4,"woven","screens"),
    "Desk and Wall": (8,4,3,"plain","desk"),
    "Wood Live Room": (11,5,3.5,"planks","diffuser"),
    "Brick Tracking Room": (10,5,3.3,"brick","mic"),
    "Neutral Mix Room": (10,5,3,"foam","console"),
    "Plaster Parlor": (9,5,3.5,"moulding","window"),
    "Small Workshop": (9,4,3,"pegboard","bench"),
    "Upholstered Lounge": (10,5,3,"fabric","sofa"),
    "Mirror Practice Room": (10,4,3,"glass","rail"),
    "Maple Studio": (11,5,3.6,"slats","console"),
    "Bamboo Room": (9,4,3,"bamboo","ledge"),
    "High Ceiling Studio": (10,5,5.4,"planks","clouds"),
}


def room_scene(s,spec):
    w,d,h,wall,prop=spec
    s.room(w,d,h)
    if wall in ("slats","bamboo","planks","fabric","curtain","woven","glass"):
        count={"slats":25,"bamboo":32,"planks":13,"fabric":18,"curtain":30,"woven":24,"glass":4}[wall]
        for i in range(1,count):
            x=w*i/count
            s.path([(x,d,0),(x,d,h)],DETAIL)
            if wall in ("bamboo","curtain"):
                s.path([(x+.08,d,0),(x+.08,d,h)],DETAIL,width=.5)
        if wall in ("woven","bamboo","glass"):
            for i in range(1,12 if wall=="woven" else 3):
                z=h*i/(12 if wall=="woven" else 3)
                s.path([(0,d,z),(w,d,z)],DETAIL)
    if wall in ("foam","brick","tile","pegboard","moulding"):
        rows=3 if wall=="moulding" else 7
        for j in range(rows):
            z=h*j/rows
            s.path([(0,d,z),(w,d,z)],DETAIL,width=.6)
            for i in range(12):
                x=w*(i+(.5 if wall=="brick" and j%2 else 0))/12
                if wall=="pegboard":
                    s.path([(x,d,z),(x+.08,d,z+.06)],EDGE)
                elif wall!="moulding":
                    s.path([(x,d,z),(x+(w/24 if wall=="foam" else 0),d,z+h/rows)],DETAIL,width=.65)
    if prop in ("console","desk","bench","ledge"):
        s.box(w*.22,d*.24,.98,w*.49,1.3,.17)
        for x in (w*.24,w*.67):
            s.box(x,d*.35,0,.15,.55,1)
        if prop=="console":
            for x in (.28,.56):
                s.box(w*x,d*.42,1.15,1.1,.24,.7)
            for i in range(9):
                s.path([(w*.31+i*.22,d*.26,1.17),(w*.31+i*.22,d*.38,1.17)],EDGE)
        if prop=="bench": s.cylinder(w*.53,d*.36,1.15,.35,.6)
    elif prop in ("mic","speakers","driver"):
        if prop=="mic":
            x,y=w*.48,d*.46
            for a in (0,2.1,4.2): s.path([(x+math.cos(a)*.7,y+math.sin(a)*.7,0),(x,y,.18),(x,y,1.8)])
            s.path([(x-.35,y,2.1),(x+.45,y,1.65)],EDGE,width=2.6)
        else:
            for x in ([w*.43] if prop=="driver" else [w*.2,w*.68]):
                s.box(x,d*.4,0,1,.7,1.7)
                for z,r in ((.62,.32),(1.26,.16)):
                    s.path([(x+.5+r*math.cos(i*math.tau/30),d*.4,z+r*math.sin(i*math.tau/30)) for i in range(31)])
    elif prop in ("door","window","absorbers","screens","diffuser"):
        n={"door":1,"window":2,"absorbers":4,"screens":3,"diffuser":13}[prop]
        for i in range(n):
            sx=w/(n+1)*(i+1)
            width=min(w*.25,w/(n+1)*.66)
            sy=d*(.32+.15*(i%2)) if prop=="screens" else d-.22
            s.box(sx-width/2,sy,.12 if prop=="door" else h*.18,width,.15+.10*(i%3),h*(.77 if prop=="door" else .62))
    elif prop=="bath":
        s.box(1,1,0,w*.64,d*.42,.85)
        s.ring(w*.45,d*.46,.88,w*.24,d*.16)
    elif prop=="sofa":
        s.box(w*.17,1,0,w*.6,1.7,.7)
        s.box(w*.17,2.4,.7,w*.6,.28,.72)
        for x in (w*.17,w*.72): s.box(x,1,.7,.42,1.4,.37)
    elif prop=="clouds":
        for x in (2,4.5,7): s.box(x,1.3,h-.8,1.7,2,.14)
    elif prop=="rail":
        s.path([(w*.12,d-.42,h*.47),(w*.9,d-.42,h*.47)],EDGE,width=2.5)
    s.ray([(w*.1,.2,.55),(w*.46,d-.08,h*.54),(w*.83,.3,.58)])


HALLS = {
    "Stone Cathedral":"cathedral","Velvet Recital Hall":"velvet","Wide Concert Hall":"concert",
    "Empty Theater":"theater","Oak Auditorium":"oak","Draped Stage":"curtains","Upper Balcony":"balcony",
    "Choral Vault":"vault","Atrium Concert":"atrium","Long Wooden Chapel":"chapel",
    "Canvas Theater":"tent","Open Amphitheater":"amphitheater",
}


def hall_scene(s,kind):
    w=15 if kind in ("concert","chapel","cathedral") else 12
    d=6
    s.path([(0,0,0),(w,0,0),(w,d,0),(0,d,0)],EDGE,FLOOR)
    if kind=="amphitheater":
        for j in range(6):
            r=2+j*.7
            s.path([(6+r*math.cos(i*math.pi/40),r*math.sin(i*math.pi/40),j*.24) for i in range(41)])
    else:
        s.box(.4,.5,0,2.2,5,.55)
        if kind in ("cathedral","vault","chapel","atrium","tent"):
            for x in range(0,w+1,2 if kind=="atrium" else 3):
                if kind in ("chapel","tent"): s.path([(x,0,0),(x,0,2),(x,3,4.8),(x,6,2),(x,6,0)])
                else: s.arch(x,0,d,4.6 if kind=="cathedral" else 3.6)
            for y,z in ((0,0),(3,4.8 if kind in ("chapel","tent") else 3.9),(6,0)):
                s.path([(0,y,z),(w,y,z)],DETAIL)
        if kind in ("theater","velvet","curtains","oak","concert","balcony"):
            s.path([(0,0,0),(0,d,0),(0,d,3.4),(0,0,3.4)],EDGE,BACK)
            if kind in ("velvet","curtains"):
                for i in range(22):
                    y=i*d/22
                    s.path([(.1,y,.55 if i<6 or i>15 else 2.65),(.1,y,3.4)],DETAIL)
            if kind=="theater":
                for i in range(5): s.box(.36,i*1.12,.57,.26,.92,2.15)
            if kind=="balcony": s.box(6,3,2.2,5.8,3,.32)
            if kind=="concert":
                for x in (1,4.5,8): s.box(x,2,3.1,2.4,2.6,.14)
            if kind=="oak":
                for i in range(12): s.path([(.05,i*.5,0),(.05,i*.5,3.4)],DETAIL)
        if kind=="cathedral":
            for y in (0,4.65):
                s.box(0,y,0,1.45,1.35,4.3)
                for dx,dy in ((0,0),(1.45,0),(1.45,1.35),(0,1.35)):
                    s.path([(dx,y+dy,4.3),(.73,y+.68,5.9)])
            for x in (4,7,10,13):
                s.arch(x,.5,2,2.25)
        if kind=="vault":
            for x in (0,3,6,9):
                for start,end in ((0,6),(6,0)):
                    s.path([(x+3*t/32,start+(end-start)*t/32,3.6*math.sin(t*math.pi/32)**.65) for t in range(33)],DETAIL)
        if kind!="curtains":
            for i in range(5 if kind!="concert" else 7):
                x=3.4+i*1.25
                for y in (.65,3.3): s.box(x,y,.085*i,.44,1.9,.34 if kind!="chapel" else .6)
    s.ray([(1.3,2,.7),(w*.46,5.5,2.1),(w*.87,1,.65)])


LANDSCAPES = {
    "Mountains":"peaks","Forest":"forest","Canyon Switchback":"canyon","Snowy Clearing":"snow",
    "Pine Hillside":"pines","Cliff Face":"cliff","Across the Lake":"lake","Rock Garden":"rocks","Distant Ridge":"ridge",
}


def landscape(s,kind):
    def elevation(x,y):
        t=x/16
        def peak(mid,span,h):
            return h*max(0,1-abs(t-mid)/span)
        ridge=peak(.25,.28,3.8)+peak(.54,.26,5)+peak(.83,.20,3.7)
        if kind=="peaks": return ridge*(.24+.76*y/6)
        if kind=="ridge": return ridge*(y/6)**2*.56
        if kind=="cliff": return (2.9+.45*math.sin(2*x))*(1 if y>3 else .04)
        if kind=="canyon": return 2.8*min(1,abs(y-3-.9*math.sin(x*.44))/2)**2
        if kind=="pines": return .25*x + .22*math.cos(y+x)
        if kind=="lake": return ridge*.54*max(0,(y-3.4)/2.6)
        return (.13 if kind=="snow" else .22)*(1+math.sin(x+y*.5))
    for j in range(12,-1,-1):
        y=j/2
        row=[(i/2,y,elevation(i/2,y)) for i in range(33)]
        s.path(row,EDGE if j in (0,12) else DETAIL,width=.8)
    for x in range(0,17):
        s.path([(x,j/2,elevation(x,j/2)) for j in range(13)],DETAIL,width=.65)
    if kind in ("forest","snow","pines"):
        count={"forest":35,"snow":13,"pines":22}[kind]
        trees=[((i*5.37+.2)%15.6,(i*2.23+.5)%5.8) for i in range(count)]
        for x,y in sorted(trees,key=lambda p:p[1]-p[0]*.24,reverse=True):
            if kind=="snow" and 4<x<11: continue
            z=elevation(x,y)
            h=1.2+.7*abs(math.sin(x*1.7))
            s.path([(x,y,z),(x,y,z+h)],EDGE)
            for f in (.27,.5,.71):
                r=(1-f)*.66
                s.path([(x-r,y,z+h*f),(x,y,z+h*(f+.29)),(x+r,y,z+h*f)],EDGE,BACK)
    if kind=="rocks":
        for i in range(14):
            x,y=(i*3.33+.7)%14.7,(i*1.83+.4)%5.5
            z=elevation(x,y)
            top=(x+.24,y+.26,z+.48+(i%3)*.23)
            for a,b in [((x-.45,y,z),(x+.61,y,z)),((x+.61,y,z),(x+.45,y+.56,z))]:
                s.path([a,b,top],EDGE,BACK)
    s.ray([(1,.4,elevation(1,.4)+.14),(7,5.7,elevation(7,5.7)+.38),(14,1,elevation(14,1)+.28)])


MASONRY = {
    "Stairwell":"stairs","Parking Garage":"garage","Underground Platform":"platform","Cistern Steps":"cistern",
    "Basalt Tunnel":"tunnel","Concrete Loading Bay":"bay","Brick Underpass":"underpass","Flooded Vault":"flood",
    "Granite Courtyard":"court","Gallery Stair":"gallery",
}


def masonry(s,kind):
    if kind in ("underpass","tunnel","flood","platform"):
        d=5 if kind!="platform" else 7
        h={"underpass":2.4,"tunnel":3.5,"flood":4,"platform":3}[kind]
        for x in range(0,14,2): s.arch(x,0,d,h)
        for i in range(13):
            y=i*d/12
            z=h*math.sin(math.pi*i/12)**.65
            s.path([(0,y,z),(12,y,z)],DETAIL,width=.7)
        if kind=="platform":
            s.box(0,3.9,0,12,2.1,.52)
            for x in range(12): s.path([(x,.5,.08),(x,2.7,.08)],EDGE)
            for y in (1,2.15): s.path([(0,y,.16),(12,y,.16)])
        if kind=="flood":
            for i in range(5): s.ring(4+i*1.15,2,.4,.4+i*.17,.18+i*.10,DETAIL)
        if kind=="underpass": s.box(3,.15,2.48,4,5,.26)
    else:
        s.room(12,5,2 if kind=="court" else 3)
        if kind in ("stairs","gallery","cistern"):
            for i in range(9): s.box(1+i*.67,1,0,.68,2.2,.19*(i+1))
            s.box(7.05,1,0,2.2,2.2,1.72)
            if kind=="stairs":
                for i in range(6): s.box(6.4-i*.7,3.2,1.72,.72,1.65,.22*(i+1))
            if kind=="gallery":
                s.path([(1,1,1),(7.2,1,2.7),(9.1,1,2.7)])
                for i in range(0,9,2): s.path([(1+i*.67,1,.19*i),(1+i*.67,1,1+.19*i)])
            if kind=="cistern":
                for i in range(4): s.ring(8,1,.12,.7+i*.34,.23+i*.14,DETAIL)
        elif kind=="garage":
            for x in (1,5,9):
                for y in (1,4): s.box(x,y,0,.38,.38,2.5)
                s.box(x,.4,2.5,.48,4.6,.25)
        elif kind=="bay":
            s.box(.2,2,0,11,2.8,.8)
            for i in range(3): s.box(3+i*2.4,3,.8,1.4,1.4,1.2-i*.2)
        else:
            for i in range(7): s.box(i*1.6,4.7,0,1.45,.25,2.3)
    s.ray([(.8,.4,.65),(5,4.3,1.8),(10.8,.5,.55)])


MACHINES = {
    "Grain Silo":"silo","Steel Coil":"coil","Copper Duct":"duct","Rain Collector":"rain",
    "Grated Walkway":"grate","Machine Hall":"machines","Hollow Vessel":"vessel","Glass Spiral":"spiral",
    "Telegraph Plates":"plates","Spaced Mirrors":"mirrors",
}


def machine(s,kind):
    if kind in ("silo","rain","vessel"):
        r,h={"silo":(2,4.2),"rain":(2.8,1.9),"vessel":(2.15,2.8)}[kind]
        s.cylinder(4,2,.25,r,h)
        for j in range(1,5): s.ring(4,2,.25+h*j/5,r,r,DETAIL)
        if kind=="silo":
            for i in range(12):
                a=i*math.tau/12
                s.path([(4+r*math.cos(a),2+r*math.sin(a),h+.25),(4,2,h+1)])
            s.cylinder(10,2,.25,1.4,3.5)
            s.box(4,2,h,6,.45,.17)
        elif kind=="rain":
            for i in range(4): s.ring(4,2,h+.25-.18*i,r*(1-i*.2),r*(1-i*.2),DETAIL)
            s.box(6.4,1.8,.52,2.3,.45,.45)
        else:
            s.cylinder(4,2,h+.25,1,.65)
            for x in (2,5.8): s.box(x,1.4,0,.4,1.1,.35)
        s.ray([(4-r,2,.65),(4+r*.72,2,h),(4-r*.64,2,h*.5),(4+r,2,.82)])
    elif kind in ("coil","spiral"):
        s.box(0,0,0,11,2,.16)
        turns=9 if kind=="coil" else 4
        for offset in (0,.12):
            points=[]
            for i in range(361):
                t=i/360
                a=t*math.tau*turns
                r=(1.05 if kind=="coil" else .58+.92*t)+offset
                points.append((.5+10*t,1+r*math.cos(a),1.72+r*math.sin(a)))
            s.path(points,EDGE if offset==0 else DETAIL)
        s.ray([(.5,1,1.7),(3.2,1,2.65),(6.8,1,.8),(10.4,1,1.8)])
    elif kind=="duct":
        s.box(0,1,.55,8,1.9,1.45)
        s.box(8,1,.55,1.9,4.5,1.45)
        for x in range(1,8): s.path([(x,1,.55),(x,1,2),(x,2.9,2)],DETAIL)
        s.ray([(.2,.98,1.3),(3.4,.98,1.83),(6.6,.98,.77),(8.7,1,1.58),(9.7,5.25,1.3)])
    elif kind in ("plates","mirrors"):
        for i in reversed(range(5)):
            x=.5+i*2.0
            y=(i%2)*1.25 if kind=="mirrors" else .3
            s.box(x,y,.3,.13,2.7,2.4 if kind=="mirrors" else 1.6+i*.17)
            s.box(x-.27,y+.85,0,.7,1,.3)
            if kind=="mirrors": s.path([(x+.14,y+.45,.64),(x+.14,y+2.4,2.35)],DETAIL)
        s.ray([(.68+i*2,(i%2)*2+.45,1.18+.22*(i%2)) for i in range(5)])
    elif kind=="grate":
        s.box(0,0,.8,12,2.6,.18)
        for i in range(33): s.path([(i*.36,0,1),(i*.36,2.6,1)],DETAIL)
        for y in (0,2.6):
            s.path([(0,y,2.1),(12,y,2.1)])
            for x in (0,3,6,9,12): s.path([(x,y,.8),(x,y,2.1)])
        s.ray([(.4,.2,1.3),(4.1,2.5,1.5),(8.1,.1,1.26),(11.6,2.5,1.45)])
    else:
        s.room(14,6,3.6)
        for i in range(4):
            x=1+3*i
            s.box(x,1,0,2.4,2,.45)
            s.cylinder(x+1.1,2,.45,.79,1.14+i*.16)
        s.ray([(.5,1,1.3),(6.5,5.9,2.8),(12.9,.3,.8)])


def metal_pipe(scene):
    """Draw a longitudinal cutaway with a wave route down the bore."""
    length, bore, shell, flange = 12, 1.10, 1.25, 1.56

    eye = (-11, -17, 6.5)
    target = (length/2, 0, -.15)

    def unit(vector):
        magnitude = math.hypot(*vector)
        return tuple(value/magnitude for value in vector)

    def dot(a, b):
        return sum(x*y for x, y in zip(a, b))

    forward = unit(tuple(end-start for end, start in zip(target, eye)))
    right = unit((forward[1], -forward[0], 0))
    up = (right[1]*forward[2], -right[0]*forward[2], right[0]*forward[1]-right[1]*forward[0])

    def perspective(x, y, z):
        point = (x-eye[0], y-eye[1], z-eye[2])
        depth = dot(point, forward)
        return dot(point, right)/depth, -dot(point, up)/depth

    scene.project_point = perspective

    def section(x, radius, angle):
        return x, radius * math.cos(angle), radius * math.sin(angle)

    def arc(x, radius, start=0, end=math.tau):
        return [section(x, radius, start+(end-start)*i/48) for i in range(49)]

    def rim(x, outer, inner, fill, edge):
        for i in range(48):
            a, b = math.tau*i/48, math.tau*(i+1)/48
            scene.path([section(x,outer,a), section(x,outer,b),
                        section(x,inner,b), section(x,inner,a)], fill, fill)
        scene.path(arc(x, outer), edge)
        scene.path(arc(x, inner), edge, width=.8)

    def flange_at(front, back, near):
        edge = EDGE if near else DETAIL
        direction = math.atan2(eye[2], eye[1])
        half = math.acos(flange / math.hypot(eye[1], eye[2]))
        start, end = direction - half, direction + half
        side = arc(front, flange, start, end) + arc(back, flange, start, end)[::-1]
        scene.path(side, DETAIL, SIDE)
        rim(front, flange, bore, CAP if near else BACK, edge)
        for index in range(9):
            angle = math.tau*index/9
            _, y, z = section(front, 1.37, angle)
            scene.path([(front, y+.075*math.cos(math.tau*i/6), z+.075*math.sin(math.tau*i/6))
                        for i in range(7)], DETAIL, FLOOR)

    flange_at(length-.24, length, near=False)
    # The foreground wall is cut away so the path stays visible inside the bore.
    for start, end, material in ((0, 2.15, BACK), (3.2, 5.1, SIDE)):
        near = arc(.24, shell, start, end)
        far = arc(length-.24, shell, start, end)
        scene.path(near + list(reversed(far)), EDGE, material)
        for i in range(4, 48, 4):
            scene.path([near[i],far[i]], DETAIL, width=.6)
        for x in (1.45, 3.6, 6, 8.4, 10.55):
            scene.path(arc(x,shell,start,end), DETAIL, width=.8)

    for x in (2.35, 9.35):
        scene.box(x,-.57,-1.7,.62,1.05,.18)
        for y in (-.56,.42):
            scene.box(x+.1,y,-1.51,.43,.12,.48)
    flange_at(0, .24, near=True)

    source, tip = .55, length-.65
    scene.ray([(source,0,0), (tip,0,0)])


def main():
    source = ROOT / "Source/Inserts/AcousticSpaces"
    catalog=(source/"AcousticSpacePresets.h").read_text()
    names=re.findall(r'^    \{"([^"]+)",',catalog,re.M)
    recipes=[(ROOMS,room_scene),(HALLS,hall_scene),(LANDSCAPES,landscape),(MASONRY,masonry),(MACHINES,machine)]
    diagrams={name:(draw,spec) for group,draw in recipes for name,spec in group.items()}
    assert names[0]=="Metal Pipe" and set(names[1:])==set(diagrams)
    atlas=Image.new("RGBA",(8*TILE[0],math.ceil(len(names)/8)*TILE[1]))
    thumb_size=(144,54)
    thumbs=Image.new("RGBA",(8*thumb_size[0],8*thumb_size[1]))
    routes = []
    for index,name in enumerate(names):
        scene=Drawing()
        if index == 0:
            metal_pipe(scene)
        else:
            draw,spec=diagrams[name]
            draw(scene,spec)
        route = scene.normalized_wave_route()
        assert 2 <= len(route) <= 5, name
        points = ", ".join(f"{{{x:.5f}f, {y:.5f}f}}" for x, y in route)
        routes.append("    {{{" + points + "}}, " + str(len(route)) + "}, // " + name)
        image=scene.render()
        atlas.paste(image,((index%8)*TILE[0],(index//8)*TILE[1]))
        # Use the full silhouette and heavier strokes at list scale.
        scene.shapes=[(points,colour,fill,width*1.9) for points,colour,fill,width in scene.shapes]
        thumb=scene.render()
        thumb=thumb.crop(thumb.getbbox())
        thumb.thumbnail(thumb_size,Image.Resampling.LANCZOS)
        thumbs.paste(thumb,(index%8*thumb_size[0]+(thumb_size[0]-thumb.width)//2,
                            index//8*thumb_size[1]+(thumb_size[1]-thumb.height)//2))
    thumbs.save(ROOT/"Assets/AcousticSpaceThumbnails.png",optimize=True)
    atlas = atlas.quantize(colors=240,method=Image.Quantize.FASTOCTREE)
    atlas.save(ROOT/"Assets/AcousticSpaceDiagrams.png",optimize=True)
    (source/"AcousticSpaceWaveRoutes.h").write_text(
        "#pragma once\n\n#include <juce_graphics/juce_graphics.h>\n#include <array>\n\n"
        "namespace studio::acousticSpaces\n{\n"
        "struct WaveRoute\n{\n    std::array<juce::Point<float>, 5> points;\n    size_t size;\n};\n\n"
        "// Generated by scripts/draw-acoustic-spaces.py in preset order.\n"
        + f"inline constexpr std::array<WaveRoute, {len(routes)}> waveRoutes {{{{\n"
        + "\n".join(routes) + "\n}};\n}\n", encoding="utf-8", newline="\n")


if __name__=="__main__":
    main()
