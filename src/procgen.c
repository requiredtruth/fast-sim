#include "estate.h"
// every model in the game is built here from code: cars, people, hair, guns, props, and the
// animation clips. nothing is loaded from disk. units: metres, y up, +z forward, +x is the model's left.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

CarModel car_models[CAR_MODELS];
Mesh body_mesh[BODY_COUNT];
Mesh hair_mesh[HAIR_COUNT];
Mesh gun_mesh[W_COUNT];
Mesh prop_mesh[PROP_COUNT];
Mesh item_mesh[ICON_COUNT];
Skeleton skel;
Clip clips[A_COUNT];

// ---------------------------------------------------------------- mesh builder

typedef struct {
    float *v, *n, *bw;
    unsigned char *c, *bi;
    unsigned short *ix;
    int nv, ni, cv, ci;
    bool skin;
} MB;

static Vector3 V3(float x, float y, float z) { return (Vector3){ x, y, z }; }
static Vector3 add(Vector3 a, Vector3 b) { return Vector3Add(a, b); }
static Vector3 sub(Vector3 a, Vector3 b) { return Vector3Subtract(a, b); }
static Vector3 scl(Vector3 a, float k) { return Vector3Scale(a, k); }

typedef struct { unsigned char r, g, b, a; } RGBA;
static RGBA rgba(uint32_t hex, int a) { return (RGBA){ hex >> 16 & 255, hex >> 8 & 255, hex & 255, (unsigned char)a }; }

// current skinning for new vertices: up to two bones
static int cur_b0, cur_b1;
static float cur_w1;

static int mb_vert(MB *m, Vector3 p, Vector3 n, RGBA c)
{
    if (m->nv == m->cv) {
        m->cv = m->cv ? m->cv * 2 : 512;
        m->v = realloc(m->v, m->cv * 12); m->n = realloc(m->n, m->cv * 12); m->c = realloc(m->c, m->cv * 4);
        if (m->skin) { m->bi = realloc(m->bi, m->cv * 4); m->bw = realloc(m->bw, m->cv * 16); }
    }
    int i = m->nv++;
    n = Vector3Normalize(n);
    memcpy(m->v + i * 3, &p, 12); memcpy(m->n + i * 3, &n, 12);
    m->c[i * 4] = c.r; m->c[i * 4 + 1] = c.g; m->c[i * 4 + 2] = c.b; m->c[i * 4 + 3] = c.a;
    if (m->skin) {
        unsigned char *b = m->bi + i * 4;
        float *w = m->bw + i * 4;
        b[0] = (unsigned char)cur_b0; b[1] = (unsigned char)cur_b1; b[2] = b[3] = 0;
        w[0] = 1 - cur_w1; w[1] = cur_w1; w[2] = w[3] = 0;
    }
    return i;
}

static void mb_tri(MB *m, int a, int b, int c)
{
    if (m->ni + 3 > m->ci) { m->ci = m->ci ? m->ci * 2 : 1024; m->ix = realloc(m->ix, m->ci * 2); }
    m->ix[m->ni++] = (unsigned short)a; m->ix[m->ni++] = (unsigned short)b; m->ix[m->ni++] = (unsigned short)c;
}

// flat quad; the normal is turned to face away from `in`, a point inside the part
static void mb_quad(MB *m, Vector3 a, Vector3 b, Vector3 c, Vector3 d, RGBA col, Vector3 in)
{
    Vector3 n = Vector3CrossProduct(sub(b, a), sub(d, a));
    if (Vector3LengthSqr(n) < 1e-12f) n = Vector3CrossProduct(sub(c, b), sub(d, b));
    Vector3 mid = scl(add(add(a, b), add(c, d)), 0.25f);
    if (Vector3DotProduct(n, sub(mid, in)) < 0) n = Vector3Negate(n);
    int i0 = mb_vert(m, a, n, col), i1 = mb_vert(m, b, n, col), i2 = mb_vert(m, c, n, col), i3 = mb_vert(m, d, n, col);
    mb_tri(m, i0, i1, i2); mb_tri(m, i0, i2, i3);
}

static void mb_tri_flat(MB *m, Vector3 a, Vector3 b, Vector3 c, RGBA col, Vector3 in)
{
    Vector3 n = Vector3CrossProduct(sub(b, a), sub(c, a));
    Vector3 mid = scl(add(add(a, b), c), 1 / 3.0f);
    if (Vector3DotProduct(n, sub(mid, in)) < 0) n = Vector3Negate(n);
    mb_tri(m, mb_vert(m, a, n, col), mb_vert(m, b, n, col), mb_vert(m, c, n, col));
}

// box from two corners
static void mb_box(MB *m, Vector3 lo, Vector3 hi, RGBA col)
{
    Vector3 c = scl(add(lo, hi), 0.5f);
    Vector3 p[8];
    for (int k = 0; k < 8; k++) p[k] = V3(k & 1 ? hi.x : lo.x, k & 2 ? hi.y : lo.y, k & 4 ? hi.z : lo.z);
    static const int f[6][4] = { { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
    for (int i = 0; i < 6; i++) mb_quad(m, p[f[i][0]], p[f[i][1]], p[f[i][2]], p[f[i][3]], col, c);
}

// Chamfered rectangular solid: flat panels, angled edge strips and clipped corners.
static void mb_bevel(MB *m,Vector3 lo,Vector3 hi,float r,RGBA col){
    Vector3 c=scl(add(lo,hi),.5f),h=scl(sub(hi,lo),.5f);r=fminf(r,fminf(h.x,fminf(h.y,h.z))*.88f);if(r<.001f){mb_box(m,lo,hi,col);return;}
    float a[3]={h.x,h.y,h.z};
    for(int axis=0;axis<3;axis++)for(int sign=-1;sign<=1;sign+=2){int u=(axis+1)%3,v=(axis+2)%3;Vector3 q[4];for(int k=0;k<4;k++){float t[3]={0};t[axis]=sign*a[axis];t[u]=((k==1||k==2)?1:-1)*(a[u]-r);t[v]=(k>=2?1:-1)*(a[v]-r);q[k]=add(c,V3(t[0],t[1],t[2]));}mb_quad(m,q[0],q[1],q[2],q[3],col,c);}
    for(int axis=0;axis<3;axis++)for(int s=-1;s<=1;s+=2)for(int t=-1;t<=1;t+=2){int u=(axis+1)%3,v=(axis+2)%3;Vector3 q[4];for(int k=0;k<4;k++){float b[3]={0};b[axis]=(k==1||k==2?1:-1)*(a[axis]-r);b[u]=s*(a[u]-(k>=2?r:0));b[v]=t*(a[v]-(k>=2?0:r));q[k]=add(c,V3(b[0],b[1],b[2]));}mb_quad(m,q[0],q[1],q[2],q[3],col,c);}
    for(int x=-1;x<=1;x+=2)for(int y=-1;y<=1;y+=2)for(int z=-1;z<=1;z+=2){Vector3 q[3];int sg[3]={x,y,z};for(int k=0;k<3;k++){float b[3];for(int j=0;j<3;j++)b[j]=sg[j]*(a[j]-(k==j?0:r));q[k]=add(c,V3(b[0],b[1],b[2]));}mb_tri_flat(m,q[0],q[1],q[2],col,c);}
}
// box with its own axes: centre, half sizes, unit axes
static void mb_obox(MB *m, Vector3 c, Vector3 h, Vector3 ax, Vector3 ay, Vector3 az, RGBA col)
{
    Vector3 p[8];
    for (int k = 0; k < 8; k++)
        p[k] = add(c, add(scl(ax, k & 1 ? h.x : -h.x), add(scl(ay, k & 2 ? h.y : -h.y), scl(az, k & 4 ? h.z : -h.z))));
    static const int f[6][4] = { { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
    for (int i = 0; i < 6; i++) mb_quad(m, p[f[i][0]], p[f[i][1]], p[f[i][2]], p[f[i][3]], col, c);
}

// cylinder between two points, n sides, smooth sides and flat caps
static void mb_cyl(MB *m, Vector3 a, Vector3 b, float r0, float r1, int n, RGBA side, RGBA cap, bool caps)
{
    Vector3 ax = Vector3Normalize(sub(b, a));
    Vector3 u = Vector3Normalize(Vector3Perpendicular(ax)), w = Vector3CrossProduct(ax, u);
    int base = m->nv;
    for (int i = 0; i <= n; i++) {
        float t = i * 2 * PI / n;
        Vector3 d = add(scl(u, cosf(t)), scl(w, sinf(t)));
        Vector3 nn = Vector3Normalize(add(d, scl(ax, (r0 - r1) / fmaxf(Vector3Distance(a, b), 1e-4f))));
        mb_vert(m, add(a, scl(d, r0)), nn, side);
        mb_vert(m, add(b, scl(d, r1)), nn, side);
    }
    for (int i = 0; i < n; i++) {
        int k = base + i * 2;
        mb_tri(m, k, k + 2, k + 3); mb_tri(m, k, k + 3, k + 1);
    }
    if (!caps) return;
    for (int e = 0; e < 2; e++) {
        Vector3 c = e ? b : a, nn = e ? ax : Vector3Negate(ax);
        float r = e ? r1 : r0;
        int ci = mb_vert(m, c, nn, cap), first = m->nv;
        for (int i = 0; i <= n; i++) {
            float t = i * 2 * PI / n;
            mb_vert(m, add(c, add(scl(u, cosf(t) * r), scl(w, sinf(t) * r))), nn, cap);
        }
        for (int i = 0; i < n; i++) mb_tri(m, ci, first + i, first + i + 1);
    }
}

// ellipsoid, smooth
static void mb_ellipsoid(MB *m, Vector3 c, Vector3 r, int seg, int rings, RGBA col)
{
    int base = m->nv;
    for (int j = 0; j <= rings; j++) {
        float ph = PI * j / rings - PI / 2;
        for (int i = 0; i <= seg; i++) {
            float th = 2 * PI * i / seg;
            Vector3 d = V3(cosf(ph) * cosf(th), sinf(ph), cosf(ph) * sinf(th));
            mb_vert(m, add(c, V3(d.x * r.x, d.y * r.y, d.z * r.z)), V3(d.x / r.x, d.y / r.y, d.z / r.z), col);
        }
    }
    for (int j = 0; j < rings; j++)
        for (int i = 0; i < seg; i++) {
            int a = base + j * (seg + 1) + i, b = a + seg + 1;
            mb_tri(m, a, b, b + 1); mb_tri(m, a, b + 1, a + 1);
        }
}

static Mesh mb_upload(MB *m)
{
    Mesh r = { 0 };
    r.vertexCount = m->nv;
    r.triangleCount = m->ni / 3;
    r.vertices = m->v; r.normals = m->n; r.colors = m->c; r.indices = m->ix;
    if (m->skin) { r.boneIds = m->bi; r.boneWeights = m->bw; r.boneCount = skel.count; }
    UploadMesh(&r, false);
    memset(m, 0, sizeof *m);
    return r;
}

// ---------------------------------------------------------------- cars

// one cross-section station of a lofted body
typedef struct { float z, hw, y0, y1, ch; } St;

enum { F_SIDE, F_TOP, F_BOTTOM, F_CHAMF_TOP, F_CHAMF_BOT };
typedef RGBA (*FaceCol)(int kind, int seg, float z);

static void sect(const St *s, Vector3 *p)
{
    float w = s->hw, c = fminf(s->ch, fminf(w * 0.45f, (s->y1 - s->y0) * 0.45f));
    p[0] = V3(-w + c, s->y0, s->z); p[1] = V3(w - c, s->y0, s->z);
    p[2] = V3(w, s->y0 + c, s->z);  p[3] = V3(w, s->y1 - c, s->z);
    p[4] = V3(w - c, s->y1, s->z);  p[5] = V3(-w + c, s->y1, s->z);
    p[6] = V3(-w, s->y1 - c, s->z); p[7] = V3(-w, s->y0 + c, s->z);
}

static int face_kind(int e)
{
    switch (e) {
    case 0: return F_BOTTOM;
    case 1: case 7: return F_CHAMF_BOT;
    case 2: case 6: return F_SIDE;
    case 3: case 5: return F_CHAMF_TOP;
    default: return F_TOP;
    }
}

static int open_rear_sections;
static bool cabin_cut, omit_rear_cap;
static float cut_z0,cut_z1,door_z0,door_z1;
static void loft(MB *m, const St *st, int n, FaceCol fc, RGBA capf, RGBA capb)
{
    Vector3 in = V3(0, (st[0].y0 + st[0].y1) * 0.5f, (st[0].z + st[n - 1].z) * 0.5f);
    for (int s = 0; s + 1 < n; s++) {
        Vector3 a[8], b[8];
        sect(&st[s], a); sect(&st[s + 1], b);
        Vector3 inner = V3(0, (st[s].y0 + st[s].y1 + st[s + 1].y0 + st[s + 1].y1) * 0.25f, (st[s].z + st[s + 1].z) * 0.5f);
        for (int e = 0; e < 8; e++) {
            if (s < open_rear_sections && e == 4) continue;
            float midz=(st[s].z+st[s+1].z)*.5f;
            if(cabin_cut && midz>cut_z0 && midz<cut_z1 && e==4) continue;
            if(cabin_cut && midz>door_z0 && midz<door_z1 && (e==2 || e==3 || e==5 || e==6)) continue;
            int f = (e + 1) & 7;
            // edge e runs from point e to e+1
            int kind = face_kind(e == 3 ? 3 : e == 4 ? 4 : e == 5 ? 5 : e);
            mb_quad(m, a[e], a[f], b[f], b[e], fc(kind, s, (st[s].z + st[s + 1].z) * 0.5f), inner);
        }
    }
    (void)in;
    for (int e = 0; e < 2; e++) {
        if(!e && omit_rear_cap) continue;
        const St *s = e ? &st[n - 1] : &st[0];
        Vector3 p[8]; sect(s, p);
        Vector3 c = V3(0, (s->y0 + s->y1) * 0.5f, s->z + (e ? -1 : 1));
        RGBA col = e ? capf : capb;
        mb_quad(m, p[0], p[1], p[4], p[5], col, c);
        mb_quad(m, p[1], p[2], p[3], p[4], col, c);
        mb_quad(m, p[5], p[6], p[7], p[0], col, c);
    }
}

static RGBA PAINT, GLASS, DARK, TRIM, CHROME, HEAD, TAIL, RUST, AMBER;
static float g_belt, g_glass_z0, g_glass_z1;

static RGBA fc_body(int kind, int seg, float z) { return kind == F_BOTTOM ? DARK : PAINT; }
static RGBA fc_cab(int kind, int seg, float z)
{
    if (kind == F_TOP) return PAINT;
    if (kind == F_BOTTOM) return DARK;
    return GLASS;
}
static RGBA fc_dark(int kind, int seg, float z) { return DARK; }
static RGBA fc_box(int kind, int seg, float z) { return kind == F_BOTTOM ? DARK : rgba(0xd8d4cc, 0); }

static Mesh wheel_mesh(float r, float w, bool offroad)
{
    MB m = { 0 };
    RGBA tire = rgba(0x161616, 0), rim = rgba(offroad ? 0x3a3a3c : 0x9a9ca0, 0), hub = rgba(0x444446, 0);
    int n = 18;
    float hw = w * 0.5f, rr = r * (offroad ? 0.52f : 0.62f);
    // tread with a rounded shoulder: three bands
    mb_cyl(&m, V3(-hw, 0, 0), V3(-hw * 0.7f, 0, 0), r * 0.9f, r, n, tire, tire, false);
    mb_cyl(&m, V3(-hw * 0.7f, 0, 0), V3(hw * 0.7f, 0, 0), r, r, n, tire, tire, false);
    mb_cyl(&m, V3(hw * 0.7f, 0, 0), V3(hw, 0, 0), r, r * 0.9f, n, tire, tire, false);
    // sidewalls
    for (int s = -1; s <= 1; s += 2) {
        float x = hw * s;
        int base = m.nv;
        for (int i = 0; i <= n; i++) {
            float t = i * 2 * PI / n;
            Vector3 d = V3(0, cosf(t), sinf(t));
            mb_vert(&m, V3(x, d.y * r * 0.9f, d.z * r * 0.9f), V3((float)s, 0, 0), tire);
            mb_vert(&m, V3(x * 0.92f, d.y * rr, d.z * rr), V3((float)s, 0, 0), tire);
        }
        for (int i = 0; i < n; i++) { int k = base + i * 2; mb_tri(&m, k, k + 2, k + 3); mb_tri(&m, k, k + 3, k + 1); }
    }
    // rim dish and spokes on the outer (+x) side
    mb_cyl(&m, V3(hw * 0.92f, 0, 0), V3(hw * 0.6f, 0, 0), rr, rr * 0.85f, n, rim, rim, true);
    mb_cyl(&m, V3(hw * 0.95f, 0, 0), V3(hw * 0.8f, 0, 0), rr * 0.25f, rr * 0.25f, 8, hub, hub, true);
    for (int k = 0; k < (offroad ? 6 : 5); k++) {
        float t = k * 2 * PI / (offroad ? 6 : 5);
        Vector3 d = V3(0, cosf(t), sinf(t)), e = V3(0, -sinf(t), cosf(t));
        mb_obox(&m, add(V3(hw * 0.93f, 0, 0), scl(d, rr * 0.55f)), V3(0.012f, rr * 0.36f, 0.03f), V3(1, 0, 0), d, e, rim);
    }
    // the inner face of the wheel, dark
    mb_cyl(&m, V3(-hw * 0.92f, 0, 0), V3(-hw * 0.5f, 0, 0), rr, rr * 0.5f, n, hub, hub, true);
    return mb_upload(&m);
}

typedef struct {
    float len, width, wb, wr, ride;    // overall length, width, wheelbase, wheel radius, body floor height
    float hood_h, belt, roof, cab_z0, cab_z1, ws_rake, rear_rake;
    int style;                           // 0 sedan 1 hatch 2 wagon 3 pickup 4 suv 5 van 6 jeep 7 muscle 8 truck 9 raider
    float mass;
} CarSpec;

static void lamp(MB *m, float x, float y, float z, float hw, float hh, float d, RGBA c)
{
    mb_box(m, V3(x - hw, y - hh, z - d), V3(x + hw, y + hh, z + d), c);
}

static int insert_station(St *out,int n,float z) {
    for(int i=0;i<n-1;i++) if(z>out[i].z+.001f && z<out[i+1].z-.001f) {
        St a=out[i],b=out[i+1];float t=(z-a.z)/(b.z-a.z);
        memmove(out+i+2,out+i+1,(n-i-1)*sizeof(St));
        out[i+1]=(St){z,Lerp(a.hw,b.hw,t),Lerp(a.y0,b.y0,t),Lerp(a.y1,b.y1,t),Lerp(a.ch,b.ch,t)};
        return n+1;
    }
    return n;
}
static void cabin_shell(MB *m,St *st,int n,float z0,float z1,float d0,float d1) {
    St a[16]; memcpy(a,st,n*sizeof(St));
    n=insert_station(a,n,z0);n=insert_station(a,n,z1);
    n=insert_station(a,n,d0);n=insert_station(a,n,d1);
    cabin_cut=true;cut_z0=z0;cut_z1=z1;door_z0=d0;door_z1=d1;
    loft(m,a,n,fc_body,PAINT,PAINT);cabin_cut=false;
}
static void trim_rod(MB *m,Vector3 a,Vector3 b,float r,RGBA col) {
    if(Vector3DistanceSqr(a,b)>.00001f) mb_cyl(m,a,b,r,r,6,col,col,true);
}
static void build_cabin(MB *m,CarModel *cm,CarSpec s,float d0,float d1) {
    float W=s.width*.5f,yb=s.belt,top=s.roof,z0=s.cab_z0,z1=s.cab_z1;
    float rear=fminf(z0+s.rear_rake,z1-.25f),front=fmaxf(z1-s.ws_rake,rear+.10f);
    float wx=W-.10f,tx=W-.24f;
    RGBA fabric=rgba(0x44433e,0),seatcol=rgba(0x65594a,0),dash=rgba(0x25272a,0),floorcol=rgba(0x34312d,0);
    MB glass={0};
    mb_box(m,V3(-tx,top-.065f,rear),V3(tx,top,front),PAINT);
    mb_box(m,V3(-tx,top-.075f,rear),V3(tx,top-.062f,front),fabric);
    Vector3 in=V3(0,yb,(z0+z1)*.5f);
    mb_quad(&glass,V3(-wx,yb,z1),V3(wx,yb,z1),V3(tx,top-.06f,front),V3(-tx,top-.06f,front),GLASS,in);
    bool hatch=s.style==1||s.style==2||s.style==4||s.style==5||s.style==6;
    if(!hatch) mb_quad(&glass,V3(-tx,top-.06f,rear),V3(tx,top-.06f,rear),V3(wx,yb,z0),V3(-wx,yb,z0),GLASS,in);
    for(int sd=-1;sd<=1;sd+=2){
        int k=sd>0?0:1;float x=sd*wx,xt=sd*tx;
        Vector3 a=V3(x,yb,z0),b=V3(xt,top-.04f,rear),c=V3(xt,top-.04f,front),d=V3(x,yb,z1);
        trim_rod(m,b,c,.034f,PAINT);trim_rod(m,c,d,.035f,PAINT);trim_rod(m,a,b,.033f,PAINT);
        float ry=top-.07f,rz=Clamp(d0,rear,front),fz=Clamp(d1,rear,front);
        if(d0>z0+.12f) {
            mb_quad(&glass,a,V3(x,yb,d0),V3(xt,ry,rz),b,GLASS,in);
            trim_rod(m,V3(x,yb,d0),V3(xt,ry,rz),.027f,PAINT);
        }
        cm->door_hinge[k]=V3(sd*(W-.035f),yb,d1);
        Vector3 h=cm->door_hinge[k];MB door={0},dg={0};
        float len=d1-d0,low=s.ride+.10f-yb;
        mb_box(&door,V3(-.045f,low,-len),V3(.045f,-.015f,0),PAINT);
        mb_box(&door,V3(-.055f,low+.06f,-len+.045f),V3(.055f,-.04f,-.04f),fabric);
        mb_box(&door,V3(-.075f,-.16f,-len*.72f),V3(.075f,-.085f,-len*.37f),TRIM);
        mb_box(&door,V3(-.07f,-.09f,-len*.86f),V3(.07f,-.035f,-len*.70f),CHROME);
        Vector3 v0=sub(V3(x,yb,d0),h),v1=sub(V3(x,yb,d1),h);
        Vector3 v2=sub(V3(xt,ry,fz),h),v3=sub(V3(xt,ry,rz),h);
        mb_quad(&dg,v0,v1,v2,v3,GLASS,V3(0,-1,0));
        trim_rod(&door,v0,v3,.022f,TRIM);trim_rod(&door,v3,v2,.022f,TRIM);trim_rod(&door,v2,v1,.022f,TRIM);
        cm->door[k]=mb_upload(&door);cm->door_glass[k]=mb_upload(&dg);
    }
    if(hatch) {
        cm->trunk_hinge=V3(0,top-.045f,rear);
        MB lid={0},lg={0};Vector3 h=cm->trunk_hinge;
        Vector3 a=sub(V3(-tx,top-.06f,rear),h),b=sub(V3(tx,top-.06f,rear),h);
        Vector3 c=sub(V3(wx,yb,z0),h),d=sub(V3(-wx,yb,z0),h);
        mb_quad(&lg,a,b,c,d,GLASS,V3(0,-1,0));
        trim_rod(&lid,a,b,.037f,PAINT);trim_rod(&lid,b,c,.039f,PAINT);trim_rod(&lid,c,d,.052f,PAINT);trim_rod(&lid,d,a,.039f,PAINT);
        cm->trunk_lid=mb_upload(&lid);cm->trunk_glass=mb_upload(&lg);
        cm->trunk_center=V3(0,yb-.12f,z0+.32f);
        mb_box(m,V3(-wx+.07f,yb-.19f,z0+.04f),V3(wx-.07f,yb-.12f,z0+.65f),DARK);
        cm->trunk_width=2*(wx-.12f);cm->trunk_depth=.62f;
    }
    cm->cabin_glass=mb_upload(&glass);
    float floor=s.ride+.08f;
    mb_box(m,V3(-wx+.04f,floor,z0+.04f),V3(wx-.04f,floor+.055f,z1-.03f),floorcol);
    float seatx=.36f*s.width/1.9f,sz=(z0+z1)*.5f+.05f;
    float sy=fmaxf(floor+.17f,yb-.30f);
    for(int sd=-1;sd<=1;sd+=2){
        float x=sd*seatx;
        mb_box(m,V3(x-.20f,floor+.04f,sz-.21f),V3(x+.20f,sy,sz+.23f),TRIM);
        mb_ellipsoid(m,V3(x,sy+.025f,sz+.07f),V3(.225f,.09f,.27f),12,5,seatcol);
        mb_obox(m,V3(x,sy+.24f,sz-.23f),V3(.22f,.26f,.075f),V3(1,0,0),Vector3Normalize(V3(0,1,-.16f)),Vector3Normalize(V3(0,.16f,1)),seatcol);
        mb_ellipsoid(m,V3(x,sy+.53f,sz-.27f),V3(.14f,.10f,.07f),10,5,fabric);
        if(z0<sz-.65f && s.style!=3 && s.style!=8 && s.style!=5) {
            float rz=sz-.71f;
            if(!hatch || rz>z0+.62f) {
                mb_box(m,V3(x-.22f,floor+.10f,rz-.17f),V3(x+.22f,sy+.02f,rz+.23f),seatcol);
                mb_box(m,V3(x-.22f,sy,rz-.23f),V3(x+.22f,sy+.40f,rz-.12f),fabric);
            }
        }
    }
    float dz=z1-.16f;
    mb_box(m,V3(-wx+.03f,yb-.19f,dz-.18f),V3(wx-.03f,yb+.015f,z1-.025f),dash);
    mb_box(m,V3(-wx+.08f,yb-.15f,dz-.20f),V3(-.12f,yb-.025f,dz-.17f),fabric);
    mb_box(m,V3(-.13f,floor+.06f,sz-.16f),V3(.13f,yb-.22f,dz-.18f),dash);
    mb_cyl(m,V3(0,yb-.22f,sz+.22f),V3(0,yb-.01f,sz+.25f),.022f,.018f,8,CHROME,CHROME,true);
    mb_ellipsoid(m,V3(0,yb-.015f,sz+.25f),V3(.043f,.045f,.042f),10,5,TRIM);
    float wy=yb+.015f,wz=dz-.32f;
    cm->wheel_center=V3(seatx,wy,wz);
    MB wheel={0};float r=.155f;
    for(int j=0;j<24;j++){
        float a=j*2*PI/24,b=(j+1)*2*PI/24;
        trim_rod(&wheel,V3(r*cosf(a),r*sinf(a),0),V3(r*cosf(b),r*sinf(b),0),.019f,TRIM);
    }
    for(int j=0;j<3;j++){float a=(j*2*PI/3)+PI*.5f;trim_rod(&wheel,V3(0,0,0),V3(r*cosf(a),r*sinf(a),0),.022f,CHROME);}
    mb_cyl(&wheel,V3(0,0,-.028f),V3(0,0,.027f),.049f,.049f,14,TRIM,TRIM,true);
    cm->steering_wheel=mb_upload(&wheel);
    for(int j=0;j<3;j++){
        float x=seatx+(j-1)*.105f;
        mb_cyl(m,V3(x,yb+.043f,dz-.18f),V3(x,yb+.043f,dz-.195f),.044f,.044f,16,CHROME,TRIM,true);
        trim_rod(m,V3(x,yb+.043f,dz-.201f),V3(x+.023f,yb+.064f,dz-.201f),.004f,rgba(0xe5c8a0,0));
    }
    cm->eye=V3(seatx,fminf(top-.16f,fmaxf(yb+.27f,sy+.56f)),sz-.045f);
}

static void build_car(int id, CarSpec s)
{
    CarModel *cm = &car_models[id];
    MB m = { 0 };
    float L = s.len, W = s.width * 0.5f, zf = L * 0.5f, zr = -L * 0.5f, y0 = s.ride, yb = s.belt;
    float nose_y = s.hood_h - 0.12f;

    // lower body: nose, hood line, belt, tail
    St lower[] = {
        { zr, W - 0.08f, y0 + 0.08f, yb - 0.12f, 0.08f },
        { zr + 0.12f, W - 0.02f, y0, yb - 0.04f, 0.1f },
        { zr + 0.5f, W, y0, yb, 0.12f },
        { zf - 0.7f, W, y0, s.hood_h, 0.12f },
        { zf - 0.15f, W - 0.04f, y0 + 0.02f, nose_y, 0.1f },
        { zf, W - 0.1f, y0 + 0.08f, nose_y - 0.08f, 0.08f },
    };
    // the hood runs down from the windscreen base to the nose
    lower[3].y1 = fmaxf(s.hood_h, yb);
    if (s.style == 5 || s.style == 8) { // vans and trucks: blunt
        lower[3].y1 = yb; lower[4].y1 = yb - 0.05f; lower[5].y1 = yb - 0.15f;
    }
    if (s.style == 3 || s.style == 8) { // pickups and trucks: cab and bed are separate; body ends behind the cab
        lower[0].z = s.cab_z0 - 0.25f; lower[1].z = s.cab_z0 - 0.15f; lower[2].z = s.cab_z0;
    }
    // Split the rear deck into a real hinged lid, with a recessed cargo floor.
    bool deck = s.style == 0 || s.style == 7;
    float d1=s.cab_z1-.045f,d0=fmaxf(s.cab_z0+.09f,d1-1.20f);
    if (deck) {
        // Insert a section at the cabin rear, so opening the trunk never removes the hood.
        St rear[7] = { lower[0], lower[1], lower[2], {s.cab_z0, W, y0, yb, .12f}, lower[3], lower[4], lower[5] };
        open_rear_sections = 3;
        cabin_shell(&m,rear,7,s.cab_z0,s.cab_z1,d0,d1);
        open_rear_sections = 0;
        cm->trunk_hinge = V3(0, yb, s.cab_z0);
        cm->trunk_center = V3(0, yb-.19f, (zr+s.cab_z0)*.5f);
        cm->trunk_width = 2*(W-.20f); cm->trunk_depth = s.cab_z0-zr-.15f;
        mb_box(&m, V3(-W+.10f,yb-.24f,zr+.08f), V3(W-.10f,yb-.19f,s.cab_z0), DARK);
        mb_box(&m, V3(-W+.10f,yb-.19f,s.cab_z0-.025f), V3(W-.10f,yb,s.cab_z0+.025f), DARK);
        MB lid = {0};
        for (int k=0;k<3;k++) {
            Vector3 a[8],b[8]; sect(&rear[k],a); sect(&rear[k+1],b);
            Vector3 o=cm->trunk_hinge;
            mb_quad(&lid,sub(a[4],o),sub(a[5],o),sub(b[5],o),sub(b[4],o),PAINT,V3(0,-1,0));
            mb_quad(&lid,sub(a[5],o),sub(a[4],o),sub(b[4],o),sub(b[5],o),DARK,V3(0,1,0));
        }
        cm->trunk_lid=mb_upload(&lid);
    } else if(s.style!=9) cabin_shell(&m,lower,6,s.cab_z0,s.cab_z1,d0,d1);
    else loft(&m, lower, 6, fc_body, PAINT, PAINT);
    if (s.style == 3) {
        cm->trunk_center=V3(0,yb+.025f,(zr+s.cab_z0)*.5f);
        cm->trunk_width=2*(W-.16f); cm->trunk_depth=s.cab_z0-zr-.15f;
    }

    if(s.style!=9) build_cabin(&m,cm,s,d0,d1);
    // beds, boxes and cages
    if (s.style == 3) {
        float bz0 = zr + 0.05f, bz1 = s.cab_z0 - 0.05f, by = yb + 0.02f;
        St bed[] = { { bz0, W, y0, by, 0.06f }, { bz1, W, y0, by, 0.06f } };
        open_rear_sections=1;omit_rear_cap=true;loft(&m, bed, 2, fc_body, PAINT, PAINT);omit_rear_cap=false;open_rear_sections=0;
        mb_box(&m,V3(-W+.09f,y0+.07f,bz0+.08f),V3(W-.09f,y0+.12f,bz1-.05f),DARK);
        cm->trunk_center.y=y0+.13f;
        // Real open bed: remove the center of the deck and articulate the tailgate.
        cm->trunk_hinge=V3(0,y0+.10f,bz0);
        MB gate={0};mb_box(&gate,V3(-W+.04f,0,-.045f),V3(W-.04f,by-y0-.10f,.045f),PAINT);cm->trunk_lid=mb_upload(&gate);
        for (int sd = -1; sd <= 1; sd += 2) mb_box(&m, V3(sd * W - 0.04f, by, bz0), V3(sd * W + 0.04f, by + 0.03f, bz1), TRIM);
    }
    if (s.style == 8) {
        float bz0 = zr + 0.02f, bz1 = s.cab_z0 - 0.12f;
        St box[] = { { bz0, W + 0.05f, y0 + 0.1f, s.roof + 0.35f, 0.05f }, { bz1, W + 0.05f, y0 + 0.1f, s.roof + 0.35f, 0.05f } };
        omit_rear_cap=true;loft(&m, box, 2, fc_box, rgba(0xc8c4bc, 0), rgba(0xd8d4cc, 0));omit_rear_cap=false;
        cm->trunk_hinge=V3(0,s.roof+.35f,bz0);
        cm->trunk_center=V3(0,y0+.14f,bz0+.70f);cm->trunk_width=2*W-.25f;cm->trunk_depth=1.20f;
        MB lid={0};mb_box(&lid,V3(-W,-s.roof-.24f+y0,-.025f),V3(W,0,.025f),rgba(0xc8c4bc,0));cm->trunk_lid=mb_upload(&lid);
        if(id==CAR_RV){
            // Bare motorhome shell: furnishings are separate movable cargo, not welded mesh.
            float floor=y0+.14f;
            cm->trunk_center=V3(0,floor,(bz0+bz1)*.5f);cm->trunk_width=2*W-.32f;cm->trunk_depth=bz1-bz0-.22f;
            mb_box(&m,V3(-W+.08f,floor-.08f,bz0+.04f),V3(W-.08f,floor,bz1-.02f),rgba(0x817057,0));
            // Thin floorboard seams and wall skirting, leaving the whole bay available.
            for(int j=1;j<9;j++){float x=-W+.09f+(2*W-.18f)*j/9;mb_box(&m,V3(x-.004f,floor,bz0+.05f),V3(x+.004f,floor+.003f,bz1-.04f),rgba(0x675d4b,0));}
            for(int side=-1;side<=1;side+=2){float x=side*(W-.09f);mb_box(&m,V3(x-.025f,floor,bz0+.05f),V3(x+.025f,floor+.09f,bz1-.04f),rgba(0xada291,0));}
            // Rear-side ladder, roof perimeter rack and detailed trim.
            for(int k=0;k<2;k++){float z=bz0+.38f+k*.38f;mb_box(&m,V3(W+.075f,.28f,z-.022f),V3(W+.13f,s.roof+.46f,z+.022f),rgba(0x9da9a8,0));}
            for(int k=0;k<9;k++){float y=.42f+k*.25f;mb_box(&m,V3(W+.075f,y,bz0+.36f),V3(W+.16f,y+.043f,bz0+.78f),rgba(0xa9b1b1,0));}
            for(int side=-1;side<=1;side+=2)mb_box(&m,V3(side*(W-.13f)-.023f,s.roof+.43f,bz0+.12f),V3(side*(W-.13f)+.023f,s.roof+.55f,bz1-.12f),rgba(0x747d7c,0));
            // Exterior trim, roof vents, utility hatches, and contrasting interior details.
            mb_box(&m,V3(-.37f,s.roof+.35f,bz0+1.0f),V3(.37f,s.roof+.43f,bz0+1.72f),rgba(0x666d69,0));
            mb_box(&m,V3(-.29f,s.roof+.43f,bz0+1.08f),V3(.29f,s.roof+.49f,bz0+1.64f),rgba(0xb6c3bc,0));
            for(int sd=-1;sd<=1;sd+=2){float xx=sd*(W+.067f);mb_box(&m,V3(xx-.014f,floor+.12f,bz0+.44f),V3(xx+.014f,floor+.48f,bz0+1.15f),rgba(0x4d514d,0));mb_box(&m,V3(xx-.022f,floor+.17f,bz0+.50f),V3(xx+.022f,floor+.43f,bz0+1.09f),rgba(0xc9c7b9,0));}
            // Interior trim, roof ribs and wall inset seams (no fixed furniture).
            for(int sd=-1;sd<=1;sd+=2){float xx=sd*(W-.065f);for(int j=1;j<7;j++){float z=bz0+(bz1-bz0)*j/7;mb_box(&m,V3(xx-.008f,floor+.11f,z-.007f),V3(xx+.008f,s.roof+.23f,z+.007f),rgba(0xb1a99b,0));}}
            for(int j=1;j<4;j++){float z=bz0+(bz1-bz0)*j/4;mb_box(&m,V3(-W+.08f,s.roof+.29f,z-.022f),V3(W-.08f,s.roof+.33f,z+.022f),rgba(0xb9b8ac,0));}
            // Exterior motorhome side stripe and framed windows.
            for(int sd=-1;sd<=1;sd+=2){float x=sd*(W+.061f);
                mb_box(&m,V3(x-.012f,floor+.66f,bz0+.15f),V3(x+.012f,floor+.76f,bz1-.15f),rgba(0x387d78,0));
                for(int k=0;k<2;k++){float z=bz0+.75f+k*1.35f;mb_box(&m,V3(x-.018f,floor+1.00f,z-.43f),V3(x+.018f,floor+1.50f,z+.43f),TRIM);mb_box(&m,V3(x-.025f,floor+1.05f,z-.38f),V3(x+.025f,floor+1.45f,z+.38f),rgba(0x52696c,0));}
            }
        }
        for (int k = 0; k < 5; k++) {
            float z = bz0 + (bz1 - bz0) * k / 4;
            for (int sd = -1; sd <= 1; sd += 2)
                mb_box(&m, V3(sd * (W + 0.06f) - 0.01f, y0 + 0.12f, z - 0.03f), V3(sd * (W + 0.06f) + 0.01f, s.roof + 0.33f, z + 0.03f), TRIM);
        }
    }
    if (s.style == 9) { // raider buggy: open tub, roll cage, plates, spikes
        float top = s.roof;
        RGBA bar = rgba(0x2a2a2a, 0);
        float cz0 = s.cab_z0, cz1 = s.cab_z1;
        for (int sd = -1; sd <= 1; sd += 2) {
            float x = sd * (W - 0.12f);
            mb_cyl(&m, V3(x, yb, cz1), V3(x * 0.92f, top, cz1 - 0.45f), 0.035f, 0.035f, 6, bar, bar, false);
            mb_cyl(&m, V3(x * 0.92f, top, cz1 - 0.45f), V3(x * 0.92f, top, cz0 + 0.2f), 0.035f, 0.035f, 6, bar, bar, false);
            mb_cyl(&m, V3(x * 0.92f, top, cz0 + 0.2f), V3(x, yb, cz0), 0.035f, 0.035f, 6, bar, bar, false);
        }
        mb_cyl(&m, V3(-(W - 0.12f) * 0.92f, top, cz1 - 0.45f), V3((W - 0.12f) * 0.92f, top, cz1 - 0.45f), 0.035f, 0.035f, 6, bar, bar, false);
        mb_cyl(&m, V3(-(W - 0.12f) * 0.92f, top, cz0 + 0.2f), V3((W - 0.12f) * 0.92f, top, cz0 + 0.2f), 0.035f, 0.035f, 6, bar, bar, false);
        // seats
        for (int sd = -1; sd <= 1; sd += 2) {
            mb_box(&m, V3(sd * 0.36f - 0.2f, yb - 0.25f, cz0 + 0.25f), V3(sd * 0.36f + 0.2f, yb - 0.1f, cz0 + 0.75f), DARK);
            mb_box(&m, V3(sd * 0.36f - 0.2f, yb - 0.1f, cz0 + 0.15f), V3(sd * 0.36f + 0.2f, yb + 0.45f, cz0 + 0.28f), DARK);
        }
        // front plow
        for (int k = 0; k < 5; k++) {
            float x = -W + 0.15f + k * (2 * W - 0.3f) / 4;
            mb_obox(&m, V3(x, y0 + 0.25f, zf + 0.18f), V3(0.04f, 0.22f, 0.04f), V3(1, 0, 0), Vector3Normalize(V3(0, 1, 0.6f)), Vector3Normalize(V3(0, -0.6f, 1)), RUST);
        }
        mb_box(&m, V3(-W, y0 + 0.08f, zf + 0.02f), V3(W, y0 + 0.2f, zf + 0.12f), RUST);
        // side armour plates, bolted on unevenly
        for (int sd = -1; sd <= 1; sd += 2)
            for (int k = 0; k < 3; k++) {
                float z = zr + 0.6f + k * (L - 1.2f) / 2.6f;
                mb_box(&m, V3(sd * W - 0.02f + sd * 0.02f, y0 + 0.1f + (k & 1) * 0.05f, z), V3(sd * W + 0.03f * sd + 0.02f, yb + 0.05f, z + 0.7f), RUST);
            }
    }
    if (s.style == 6) { // jeep: spare on the back, flat fenders
        mb_cyl(&m, V3(0, yb, zr - 0.02f), V3(0, yb, zr - 0.26f), s.wr * 0.95f, s.wr * 0.95f, 14, rgba(0x161616, 0), rgba(0x303032, 0), true);
    }
    if (s.style == 2 || s.style == 4) { // roof rails
        for (int sd = -1; sd <= 1; sd += 2)
            mb_box(&m, V3(sd * (W - 0.3f) - 0.025f, s.roof, s.cab_z0 + 0.2f), V3(sd * (W - 0.3f) + 0.025f, s.roof + 0.06f, s.cab_z1 - s.ws_rake - 0.1f), TRIM);
    }
    if (s.style == 7) { // muscle: hood scoop and a spoiler
        mb_box(&m, V3(-0.25f, s.hood_h - 0.02f, zf - 1.3f), V3(0.25f, s.hood_h + 0.08f, zf - 0.75f), DARK);
        mb_box(&m, V3(-W + 0.1f, yb + 0.12f, zr + 0.05f), V3(W - 0.1f, yb + 0.16f, zr + 0.32f), DARK);
        for (int sd = -1; sd <= 1; sd += 2) mb_box(&m, V3(sd * (W - 0.3f) - 0.03f, yb - 0.02f, zr + 0.15f), V3(sd * (W - 0.3f) + 0.03f, yb + 0.13f, zr + 0.22f), DARK);
    }

    // wheel arches, bumpers, lights, grille, mirrors, plates
    float wz[2] = { s.wb * 0.5f, -s.wb * 0.5f };
    for (int a = 0; a < 2; a++)
        for (int sd = -1; sd <= 1; sd += 2) {
            float x = sd * (W + 0.005f);
            mb_box(&m, V3(x - 0.02f, y0 - 0.02f, wz[a] - s.wr - 0.12f), V3(x + 0.02f, s.wr * 2 + 0.06f - 0.05f, wz[a] + s.wr + 0.12f), DARK);
            mb_box(&m, V3(x - 0.03f * sd - 0.015f, s.wr * 2 + 0.01f, wz[a] - s.wr - 0.14f), V3(x + 0.015f + 0.03f * sd, s.wr * 2 + 0.07f, wz[a] + s.wr + 0.14f), s.style == 6 || s.style == 9 ? DARK : PAINT);
        }
    bool big = s.style >= 3 && s.style != 7;
    RGBA bump = s.style == 7 || s.style == 0 ? CHROME : DARK;
    mb_bevel(&m, V3(-W + 0.02f, y0 + 0.02f, zf - 0.05f), V3(W - 0.02f, y0 + (big ? 0.3f : 0.22f), zf + 0.08f), .055f, bump);
    mb_bevel(&m, V3(-W + 0.02f, y0 + 0.02f, zr - 0.08f), V3(W - 0.02f, y0 + (big ? 0.3f : 0.22f), zr + 0.05f), .055f, bump);
    float ly = (y0 + 0.22f + nose_y) * 0.5f;
    if (s.style == 5 || s.style == 8) ly = y0 + 0.5f;
    mb_box(&m, V3(-W * 0.55f, ly - 0.09f, zf - 0.02f), V3(W * 0.55f, ly + 0.09f, zf + 0.01f + 0.02f), rgba(0x1a1a1a, 0));
    for(int j=0;j<7;j++){float y=ly-.07f+j*.022f;mb_bevel(&m,V3(-W*.53f,y,zf+.031f),V3(W*.53f,y+.009f,zf+.044f),.004f,CHROME);}
    for (int sd = -1; sd <= 1; sd += 2) {
        lamp(&m, sd * (W - 0.24f), ly, zf + 0.01f, 0.15f, 0.07f, 0.03f, HEAD);
        lamp(&m, sd * (W - 0.12f), ly - 0.12f, zf + 0.02f, 0.05f, 0.03f, 0.02f, AMBER);
        float ty = s.style == 3 ? yb - 0.15f : yb - 0.14f;
        if (s.style == 5 || s.style == 4 || s.style == 2 || s.style == 8) ty = yb - 0.05f;
        lamp(&m, sd * (W - 0.15f), ty, zr - 0.01f, 0.11f, 0.08f, 0.03f, TAIL);
        // mirror
        if (s.style != 9){float mx=sd*(W+.12f),mz=s.cab_z1-.105f;mb_ellipsoid(&m,V3(mx,yb+.045f,mz),V3(.09f,.073f,.055f),16,10,PAINT);mb_bevel(&m,V3(mx-.064f,yb-.005f,mz-.052f),V3(mx+.064f,yb+.095f,mz-.042f),.004f,CHROME);mb_cyl(&m,V3(sd*W,yb+.015f,mz),V3(mx,yb+.015f,mz),.018f,.018f,10,DARK,DARK,true);}
        // door seams
        // Door edges are now the actual movable panel boundaries.
    }
    mb_box(&m, V3(-0.2f, y0 + 0.08f, zr - 0.1f), V3(0.2f, y0 + 0.2f, zr - 0.08f), rgba(0xe4e0c8, 0));
    // underside, so the ground doesn't show through from low angles
    mb_box(&m, V3(-W + 0.15f, y0 - 0.06f, zr + 0.3f), V3(W - 0.15f, y0, zf - 0.3f), rgba(0x0c0c0c, 0));

    cm->body = mb_upload(&m);
    cm->wheel = wheel_mesh(s.wr, s.wr * 0.75f, s.style == 6 || s.style == 9 || s.style == 4);
    float tx = W - s.wr * 0.38f;
    cm->wheel_pos[0] = V3(tx, s.wr, wz[0]); cm->wheel_pos[1] = V3(-tx, s.wr, wz[0]);
    cm->wheel_pos[2] = V3(tx, s.wr, wz[1]); cm->wheel_pos[3] = V3(-tx, s.wr, wz[1]);
    cm->wheel_r = s.wr;
    cm->size = V3(s.width, s.roof+(id==CAR_RV?.35f:0), s.len);
    cm->seat = V3(0.36f * s.width / 1.9f, s.belt - 0.18f, (s.cab_z0 + s.cab_z1) * 0.5f + 0.05f);
    if (s.style == 9) { cm->seat = V3(0.36f, s.belt - 0.28f, s.cab_z0 + 0.5f); cm->eye=add(cm->seat,V3(0,.58f,0)); }
    cm->mass_kg = s.mass;
}

static void build_cars(void)
{
    PAINT = rgba(0xffffff, CM_PAINT); GLASS = rgba(0x202830, CM_GLASS); DARK = rgba(0x1c1c1e, CM_PLAIN);
    TRIM = rgba(0x101012, CM_PLAIN); CHROME = rgba(0xb8bcc2, CM_PLAIN); HEAD = rgba(0xf4f0e0, CM_HEAD);
    TAIL = rgba(0xc01010, CM_TAIL); RUST = rgba(0x5a3a26, CM_PLAIN); AMBER = rgba(0xe08a10, CM_PLAIN);
    //            len   width wb    wr    ride  hood  belt  roof  cab0   cab1  ws    rear  style mass
    build_car(CAR_SEDAN,  (CarSpec){ 4.7f, 1.82f, 2.75f, 0.33f, 0.28f, 0.86f, 0.92f, 1.45f, -1.2f, 0.85f, 0.55f, 0.5f, 0, 1500 });
    build_car(CAR_HATCH,  (CarSpec){ 4.0f, 1.72f, 2.5f, 0.31f, 0.26f, 0.84f, 0.9f, 1.48f, -1.65f, 0.75f, 0.55f, 0.25f, 1, 1200 });
    build_car(CAR_WAGON,  (CarSpec){ 4.85f, 1.82f, 2.8f, 0.33f, 0.28f, 0.86f, 0.92f, 1.5f, -2.15f, 0.85f, 0.55f, 0.12f, 2, 1600 });
    build_car(CAR_PICKUP, (CarSpec){ 5.3f, 1.95f, 3.2f, 0.4f, 0.45f, 1.12f, 1.14f, 1.85f, -0.35f, 1.15f, 0.45f, 0.08f, 3, 2000 });
    build_car(CAR_SUV,    (CarSpec){ 4.8f, 1.92f, 2.85f, 0.39f, 0.42f, 1.08f, 1.1f, 1.82f, -2.0f, 0.95f, 0.5f, 0.12f, 4, 2000 });
    build_car(CAR_VAN,    (CarSpec){ 5.0f, 1.95f, 3.0f, 0.35f, 0.34f, 1.0f, 1.08f, 2.05f, -2.4f, 1.55f, 0.55f, 0.05f, 5, 1950 });
    build_car(CAR_JEEP,   (CarSpec){ 4.1f, 1.85f, 2.45f, 0.42f, 0.5f, 1.12f, 1.14f, 1.9f, -1.7f, 0.55f, 0.18f, 0.05f, 6, 1700 });
    build_car(CAR_MUSCLE, (CarSpec){ 4.75f, 1.88f, 2.8f, 0.34f, 0.24f, 0.8f, 0.86f, 1.32f, -1.15f, 0.55f, 0.6f, 0.65f, 7, 1550 });
    build_car(CAR_TRUCK,  (CarSpec){ 6.6f, 2.2f, 4.0f, 0.46f, 0.5f, 1.35f, 1.4f, 2.3f, 1.4f, 3.0f, 0.3f, 0.02f, 8, 4200 });
    build_car(CAR_RV, (CarSpec){ 7.4f, 2.35f, 4.35f, .42f, .43f, 1.22f, 1.28f, 2.45f, 1.0f, 3.15f, .3f, .02f, 8, 3650 });
    build_car(CAR_RAIDER, (CarSpec){ 4.2f, 1.95f, 2.6f, 0.45f, 0.45f, 0.95f, 0.95f, 1.85f, -1.1f, 0.65f, 0.3f, 0.1f, 9, 1500 });
}

// ---------------------------------------------------------------- skeleton

// pelvis spine1 spine2 chest neck head | clavL armL forearmL handL | clavR armR forearmR handR |
// thighL calfL footL ballL | thighR calfR footR ballR. bind pose: standing, arms down, facing +z, bone frames = world.
static const int bone_parent[22] = { -1, 0, 1, 2, 3, 4, 3, 6, 7, 8, 3, 10, 11, 12, 0, 14, 15, 16, 0, 18, 19, 20 };
static const float bone_off[22][3] = {
    { 0, 0.98f, 0 }, { 0, 0.1f, 0 }, { 0, 0.14f, 0 }, { 0, 0.14f, 0 }, { 0, 0.15f, 0 }, { 0, 0.08f, 0 },
    { 0.05f, 0.09f, 0 }, { 0.15f, 0.0f, 0 }, { 0, -0.28f, 0 }, { 0, -0.25f, 0 },
    { -0.05f, 0.09f, 0 }, { -0.15f, 0.0f, 0 }, { 0, -0.28f, 0 }, { 0, -0.25f, 0 },
    { 0.095f, -0.05f, 0 }, { 0, -0.43f, 0 }, { 0, -0.42f, 0.0f }, { 0, -0.06f, 0.12f },
    { -0.095f, -0.05f, 0 }, { 0, -0.43f, 0 }, { 0, -0.42f, 0.0f }, { 0, -0.06f, 0.12f },
};
enum { B_PELVIS, B_SP1, B_SP2, B_CHEST, B_NECK, B_HEAD, B_CLAV_L, B_ARM_L, B_FORE_L, B_HAND_L, B_CLAV_R, B_ARM_R, B_FORE_R,
       B_HAND_R, B_THIGH_L, B_CALF_L, B_FOOT_L, B_BALL_L, B_THIGH_R, B_CALF_R, B_FOOT_R, B_BALL_R, B_N };
static Vector3 bw[B_N];   // bind world positions

static void build_skeleton(void)
{
    skel.count = B_N;
    for (int i = 0; i < B_N; i++) {
        skel.parent[i] = bone_parent[i];
        skel.bind_pos[i] = V3(bone_off[i][0], bone_off[i][1], bone_off[i][2]);
        skel.bind_rot[i] = QuaternionIdentity();
        bw[i] = bone_parent[i] < 0 ? skel.bind_pos[i] : add(bw[bone_parent[i]], skel.bind_pos[i]);
        skel.inv_bind[i] = MatrixTranslate(-bw[i].x, -bw[i].y, -bw[i].z);
    }
    skel.head = B_HEAD; skel.hand_r = B_HAND_R; skel.hand_l = B_HAND_L; skel.hips = B_PELVIS; skel.spine = B_SP2;
}

// ---------------------------------------------------------------- people

static RGBA reg(int r) { return (RGBA){ (unsigned char)r, 200, 255, 255 }; }

// a tapered tube from a to b with elliptical rings; weights blend from bone `pb` at the start to `b` along it
typedef struct { float t, rx, rz; } Ring;

static void limb(MB *m, Vector3 a, Vector3 b, const Ring *rings, int nr, int bone, int pb, float blend, int region)
{
    Vector3 ax = sub(b, a);
    float len = Vector3Length(ax);
    ax = scl(ax, 1 / len);
    Vector3 side = fabsf(ax.x) > 0.9f ? V3(0, 1, 0) : V3(1, 0, 0);
    Vector3 u = Vector3Normalize(Vector3CrossProduct(ax, Vector3CrossProduct(side, ax)));
    Vector3 w = Vector3CrossProduct(ax, u);
    // u ~ x, w ~ z for vertical limbs
    if (Vector3DotProduct(u, V3(1, 0, 0)) < 0) u = Vector3Negate(u);
    w = Vector3CrossProduct(ax, u);
    const int n = 10;
    RGBA col = reg(region);
    int base = m->nv;
    for (int r = 0; r < nr; r++) {
        Vector3 c = add(a, scl(ax, rings[r].t * len));
        float k = rings[r].t < blend ? 0.5f * (1 - rings[r].t / blend) : 0;
        cur_b0 = bone; cur_b1 = pb >= 0 ? pb : bone; cur_w1 = pb >= 0 ? k : 0;
        for (int i = 0; i <= n; i++) {
            float t = i * 2 * PI / n;
            Vector3 d = add(scl(u, cosf(t) * rings[r].rx), scl(w, sinf(t) * rings[r].rz));
            Vector3 nn = add(scl(u, cosf(t) / rings[r].rx), scl(w, sinf(t) / rings[r].rz));
            if (r == 0) nn = add(nn, scl(ax, -6));
            if (r == nr - 1) nn = add(nn, scl(ax, 6));
            mb_vert(m, add(c, d), nn, col);
        }
    }
    for (int r = 0; r + 1 < nr; r++)
        for (int i = 0; i < n; i++) {
            int p = base + r * (n + 1) + i, q = p + n + 1;
            mb_tri(m, p, q, q + 1); mb_tri(m, p, q + 1, p + 1);
        }
    // caps
    for (int e = 0; e < 2; e++) {
        int r = e ? nr - 1 : 0;
        Vector3 c = add(a, scl(ax, rings[r].t * len));
        cur_b0 = bone; cur_b1 = bone; cur_w1 = 0;
        int ci = mb_vert(m, add(c, scl(ax, e ? 0.01f : -0.01f)), e ? ax : Vector3Negate(ax), col);
        for (int i = 0; i < n; i++) {
            int p = base + r * (n + 1) + i;
            mb_tri(m, ci, p, p + 1);
        }
    }
}

static void skin_to(int b0, int b1, float w1) { cur_b0 = b0; cur_b1 = b1; cur_w1 = w1; }

// torso: rings stacked along y with weights spread over the spine bones by height
static void torso(MB *m, bool female)
{
    typedef struct { float y, rx, rz, dz; int region; } TR;
    TR fem[] = {
        { 0.84f, 0.15f, 0.11f, 0.0f, R_PANTS }, { 0.95f, 0.175f, 0.125f, -0.005f, R_PANTS }, { 1.04f, 0.15f, 0.11f, 0, R_SHIRT },
        { 1.13f, 0.125f, 0.1f, 0.005f, R_SHIRT }, { 1.25f, 0.14f, 0.115f, 0.015f, R_SHIRT }, { 1.34f, 0.155f, 0.125f, 0.02f, R_SHIRT },
        { 1.43f, 0.165f, 0.115f, 0.0f, R_SHIRT }, { 1.49f, 0.15f, 0.09f, -0.01f, R_SHIRT }, { 1.53f, 0.07f, 0.06f, -0.01f, R_SHIRT },
    };
    TR mal[] = {
        { 0.84f, 0.15f, 0.11f, 0.0f, R_PANTS }, { 0.95f, 0.16f, 0.12f, 0.0f, R_PANTS }, { 1.04f, 0.155f, 0.115f, 0.005f, R_SHIRT },
        { 1.13f, 0.155f, 0.115f, 0.01f, R_SHIRT }, { 1.25f, 0.17f, 0.12f, 0.012f, R_SHIRT }, { 1.34f, 0.185f, 0.125f, 0.01f, R_SHIRT },
        { 1.43f, 0.195f, 0.115f, 0.0f, R_SHIRT }, { 1.5f, 0.17f, 0.09f, -0.01f, R_SHIRT }, { 1.54f, 0.075f, 0.065f, -0.01f, R_SHIRT },
    };
    TR *t = female ? fem : mal;
    const int nr = 9, n = 14;
    int base = m->nv;
    for (int r = 0; r < nr; r++) {
        float y = t[r].y;
        // pick the two spine bones this height sits between
        static const float by[5] = { 0.98f, 1.08f, 1.22f, 1.36f, 1.51f };
        static const int bb[5] = { B_PELVIS, B_SP1, B_SP2, B_CHEST, B_NECK };
        int k = 0;
        while (k < 3 && y > by[k + 1]) k++;
        float f = Clamp((y - by[k]) / (by[k + 1] - by[k]), 0, 1);
        if (y < by[0]) { k = 0; f = 0; }
        skin_to(bb[k], bb[k + 1], f * f * (3 - 2 * f));
        // waist band: the shirt/pants border sits at the ring between pants and shirt
        for (int i = 0; i <= n; i++) {
            float a = i * 2 * PI / n;
            float cx = cosf(a), sz = sinf(a);
            float rz = t[r].rz * (sz > 0 ? 1.0f : 0.92f);
            if (female && r == 5 && sz > 0.3f) rz *= 1.12f;
            Vector3 p = V3(cx * t[r].rx, y, sz * rz + t[r].dz);
            mb_vert(m, p, V3(cx / t[r].rx, 0, sz / rz), reg(t[r].region));
        }
    }
    for (int r = 0; r + 1 < nr; r++)
        for (int i = 0; i < n; i++) {
            int p = base + r * (n + 1) + i, q = p + n + 1;
            mb_tri(m, p, q, q + 1); mb_tri(m, p, q + 1, p + 1);
        }
    // seat of the pants, closing the bottom
    skin_to(B_PELVIS, B_PELVIS, 0);
    int c = mb_vert(m, V3(0, 0.8f, 0), V3(0, -1, 0), reg(R_PANTS));
    for (int i = 0; i < n; i++) mb_tri(m, c, base + i, base + i + 1);
    // belt
    skin_to(B_PELVIS, B_SP1, 0.3f);
    limb(m, V3(0, 1.0f, 0), V3(0, 1.035f, 0), (Ring[]){ { 0, female ? 0.158f : 0.162f, 0.122f }, { 1, female ? 0.154f : 0.16f, 0.12f } }, 2, B_PELVIS, B_SP1, 0.0f, R_SHOES);
}

static void head(MB *m, bool female)
{
    skin_to(B_HEAD, B_HEAD, 0);
    // neck
    limb(m, V3(0, 1.48f, -0.005f), V3(0, 1.62f, 0.0f), (Ring[]){ { 0, 0.055f, 0.055f }, { 1, 0.05f, 0.05f } }, 2, B_NECK, B_HEAD, 0.5f, R_SKIN);
    skin_to(B_HEAD, B_HEAD, 0);
    mb_ellipsoid(m, V3(0, 1.71f, 0.015f), V3(0.088f, 0.115f, 0.1f), 14, 10, reg(R_SKIN));
    // jaw, nose, ears
    mb_ellipsoid(m, V3(0, 1.645f, 0.04f), V3(0.07f, 0.05f, 0.07f), 10, 6, reg(R_SKIN));
    mb_ellipsoid(m, V3(0, 1.69f, 0.112f), V3(0.016f, 0.026f, 0.022f), 6, 4, reg(R_SKIN));
    for (int s = -1; s <= 1; s += 2) {
        mb_ellipsoid(m, V3(s * 0.088f, 1.705f, 0.0f), V3(0.015f, 0.03f, 0.022f), 6, 4, reg(R_SKIN));
        mb_ellipsoid(m, V3(s * 0.034f, 1.722f, 0.096f), V3(0.014f, 0.01f, 0.008f), 6, 4, reg(R_EYES));
        mb_box(m, V3(s * 0.034f - 0.022f, 1.743f, 0.093f), V3(s * 0.034f + 0.022f, 1.75f, 0.104f), reg(R_HAIR));
    }
    if (female) mb_box(m, V3(-0.022f, 1.656f, 0.098f), V3(0.022f, 1.662f, 0.106f), reg(R_EYES));
}

static void arms_legs(MB *m, bool female)
{
    float sh = female ? 0.9f : 1.0f;
    for (int s = 0; s < 2; s++) {
        int clav = s ? B_CLAV_R : B_CLAV_L, arm = s ? B_ARM_R : B_ARM_L, fore = s ? B_FORE_R : B_FORE_L, hand = s ? B_HAND_R : B_HAND_L;
        float sx = s ? -1 : 1;
        Vector3 shp = add(bw[arm], V3(-sx * 0.02f * sh, 0, 0));
        (void)clav;
        limb(m, add(shp, V3(0, 0.03f, 0)), bw[fore], (Ring[]){ { 0, 0.06f * sh, 0.065f }, { 0.15f, 0.058f * sh, 0.06f }, { 0.6f, 0.048f * sh, 0.052f }, { 1, 0.042f * sh, 0.045f } }, 4, arm, B_CHEST, 0.2f, R_SHIRT);
        limb(m, bw[fore], add(bw[hand], V3(0, 0.02f, 0)), (Ring[]){ { 0, 0.042f * sh, 0.045f }, { 0.3f, 0.043f * sh, 0.044f }, { 1, 0.032f * sh, 0.03f } }, 3, fore, arm, 0.15f, female ? R_SKIN : R_SKIN);
        // hand: a flattened block with a thumb
        skin_to(hand, hand, 0);
        Vector3 h = bw[hand];
        mb_ellipsoid(m, add(h, V3(0, -0.043f, 0.005f)), V3(0.024f, 0.047f, 0.042f), 16, 10, reg(R_SKIN));
        for(int j=0;j<4;j++){float z=-.026f+j*.019f,y=-.095f-(j==1?.014f:j==2?.009f:0);mb_cyl(m,add(h,V3(0,-.070f,z)),add(h,V3(.005f,y,z)),.009f,.007f,10,reg(R_SKIN),reg(R_SKIN),true);mb_ellipsoid(m,add(h,V3(.005f,y,z)),V3(.0075f,.012f,.0075f),10,6,reg(R_SKIN));}
        mb_ellipsoid(m, add(h, V3(-sx * 0.0f, -0.035f, 0.042f)), V3(0.014f, 0.032f, 0.014f), 6, 4, reg(R_SKIN));
        // short sleeve cuff
        limb(m, add(bw[fore], V3(0, 0.1f, 0)), add(bw[fore], V3(0, 0.08f, 0)), (Ring[]){ { 0, 0.05f * sh, 0.054f }, { 1, 0.05f * sh, 0.054f } }, 2, arm, fore, 0.0f, R_SHIRT);
    }
    for (int s = 0; s < 2; s++) {
        int th = s ? B_THIGH_R : B_THIGH_L, ca = s ? B_CALF_R : B_CALF_L, ft = s ? B_FOOT_R : B_FOOT_L, ball = s ? B_BALL_R : B_BALL_L;
        float hw = female ? 1.04f : 1.0f;
        limb(m, add(bw[th], V3(0, 0.08f, 0)), bw[ca], (Ring[]){ { 0, 0.085f * hw, 0.09f }, { 0.2f, 0.082f * hw, 0.085f }, { 0.75f, 0.06f, 0.064f }, { 1, 0.054f, 0.058f } }, 4, th, B_PELVIS, 0.18f, R_PANTS);
        limb(m, bw[ca], add(bw[ft], V3(0, 0.02f, 0)), (Ring[]){ { 0, 0.054f, 0.058f }, { 0.25f, 0.056f, 0.062f }, { 0.85f, 0.042f, 0.045f }, { 1, 0.046f, 0.05f } }, 4, ca, th, 0.12f, R_PANTS);
        // shoe: heel block plus toe box skinned to the ball
        skin_to(ft, ft, 0);
        Vector3 f = bw[ft];
        mb_box(m, add(f, V3(-0.048f, -0.085f, -0.055f)), add(f, V3(0.048f, 0.01f, 0.06f)), reg(R_SHOES));
        skin_to(ball, ft, 0.3f);
        mb_box(m, add(f, V3(-0.046f, -0.085f, 0.06f)), add(f, V3(0.046f, -0.025f, 0.17f)), reg(R_SHOES));
    }
}

static Mesh body(bool female)
{
    MB m = { .skin = true };
    torso(&m, female);
    head(&m, female);
    arms_legs(&m, female);
    if (female) { // a little skirt flare at the hips, and sleeveless look via skin on the upper arm is skipped for clarity
        skin_to(B_PELVIS, B_PELVIS, 0);
    }
    return mb_upload(&m);
}

static Mesh hair(int kind)
{
    MB m = { .skin = true };
    skin_to(B_HEAD, B_HEAD, 0);
    RGBA h = reg(R_HAIR);
    Vector3 c = V3(0, 1.725f, 0.01f);
    switch (kind) {
    case HAIR_BUZZ:
        mb_ellipsoid(&m, add(c, V3(0, 0.012f, -0.008f)), V3(0.094f, 0.112f, 0.104f), 14, 8, h);
        break;
    case HAIR_PARTED:
        mb_ellipsoid(&m, add(c, V3(0, 0.025f, -0.01f)), V3(0.1f, 0.11f, 0.11f), 14, 8, h);
        mb_ellipsoid(&m, add(c, V3(0.035f, 0.085f, 0.04f)), V3(0.07f, 0.035f, 0.07f), 10, 6, h);
        break;
    case HAIR_LONG:
        mb_ellipsoid(&m, add(c, V3(0, 0.02f, -0.012f)), V3(0.104f, 0.118f, 0.112f), 14, 8, h);
        skin_to(B_HEAD, B_NECK, 0.4f);
        mb_box(&m, V3(-0.1f, 1.53f, -0.1f), V3(0.1f, 1.74f, -0.03f), h);
        for (int s = -1; s <= 1; s += 2) mb_box(&m, V3(s * 0.1f - 0.025f, 1.57f, -0.06f), V3(s * 0.1f + 0.025f, 1.74f, 0.04f), h);
        break;
    case HAIR_BUNS:
        mb_ellipsoid(&m, add(c, V3(0, 0.02f, -0.01f)), V3(0.1f, 0.114f, 0.108f), 14, 8, h);
        mb_ellipsoid(&m, add(c, V3(0, 0.1f, -0.085f)), V3(0.055f, 0.05f, 0.055f), 10, 6, h);
        break;
    case HAIR_BEARD:
        mb_ellipsoid(&m, add(c, V3(0, 0.012f, -0.008f)), V3(0.094f, 0.112f, 0.104f), 14, 8, h);
        mb_ellipsoid(&m, V3(0, 1.64f, 0.05f), V3(0.078f, 0.06f, 0.07f), 12, 6, h);
        break;
    case HAIR_CAP: {
        mb_ellipsoid(&m, add(c, V3(0, 0.03f, -0.01f)), V3(0.104f, 0.09f, 0.112f), 14, 8, h);
        mb_box(&m, V3(-0.085f, 1.775f, 0.08f), V3(0.085f, 1.79f, 0.2f), h);
        break;
    }
    }
    return mb_upload(&m);
}

// ---------------------------------------------------------------- guns and props

static Mesh gun(int w)
{
    MB m = { 0 };
    RGBA steel = rgba(0x2a2c30, 0), wood = rgba(0x6a4424, 0), dark = rgba(0x141416, 0);
    switch (w) {
    case W_PISTOL: // revolver
        mb_box(&m, V3(-0.016f, -0.1f, -0.04f), V3(0.016f, 0.0f, 0.0f), wood);
        mb_cyl(&m, V3(0, 0.03f, -0.01f), V3(0, 0.03f, 0.04f), 0.022f, 0.022f, 8, steel, steel, true);
        mb_cyl(&m, V3(0, 0.035f, 0.04f), V3(0, 0.035f, 0.2f), 0.009f, 0.009f, 8, steel, steel, true);
        mb_box(&m, V3(-0.012f, 0.0f, -0.05f), V3(0.012f, 0.05f, 0.04f), steel);
        break;
    case W_RIFLE:
        mb_box(&m, V3(-0.02f, -0.06f, -0.34f), V3(0.02f, 0.03f, -0.02f), wood);
        mb_box(&m, V3(-0.018f, -0.04f, -0.02f), V3(0.018f, 0.03f, 0.3f), wood);
        mb_cyl(&m, V3(0, 0.04f, -0.05f), V3(0, 0.04f, 0.62f), 0.011f, 0.009f, 8, steel, steel, true);
        mb_cyl(&m, V3(0, 0.09f, -0.06f), V3(0, 0.09f, 0.2f), 0.018f, 0.018f, 8, dark, dark, true);
        mb_box(&m, V3(-0.006f, 0.05f, 0.0f), V3(0.006f, 0.08f, 0.02f), dark);
        mb_box(&m, V3(-0.006f, 0.05f, 0.14f), V3(0.006f, 0.08f, 0.16f), dark);
        break;
    case W_SHOTGUN:
        mb_box(&m, V3(-0.022f, -0.07f, -0.36f), V3(0.022f, 0.03f, -0.03f), wood);
        mb_box(&m, V3(-0.02f, -0.02f, -0.04f), V3(0.02f, 0.035f, 0.1f), steel);
        mb_cyl(&m, V3(0.011f, 0.035f, 0.08f), V3(0.011f, 0.035f, 0.6f), 0.012f, 0.012f, 8, steel, steel, true);
        mb_cyl(&m, V3(-0.011f, 0.035f, 0.08f), V3(-0.011f, 0.035f, 0.6f), 0.012f, 0.012f, 8, steel, steel, true);
        mb_box(&m, V3(-0.024f, 0.0f, 0.18f), V3(0.024f, 0.03f, 0.34f), wood);
        break;
    case W_BAT: // a pipe with tape: melee
        mb_cyl(&m, V3(0, 0, -0.08f), V3(0, 0, 0.62f), 0.018f, 0.022f, 8, rgba(0x7a7c80, 0), steel, true);
        mb_cyl(&m, V3(0, 0, -0.08f), V3(0, 0, 0.12f), 0.022f, 0.022f, 8, rgba(0x202020, 0), dark, true);
        break;
    }
    return mb_upload(&m);
}

// Distinct compact procedural meshes for packaged survival supplies.
Mesh survival_supply_mesh[8];
static Mesh supply_model(int kind){
    MB m={0};RGBA body=rgba(0xf4f4f4,0),seam=rgba(0x777777,0),cap=rgba(0xd9d9d9,110);
    switch(kind){
    case 0: // juice carton with folded top and cap
        mb_bevel(&m,V3(-.08f,0,-.06f),V3(.08f,.23f,.06f),.009f,body);
        mb_box(&m,V3(-.075f,.19f,-.061f),V3(.075f,.21f,.061f),seam);
        mb_cyl(&m,V3(.035f,.23f,0),V3(.035f,.25f,0),.025f,.025f,12,cap,cap,true);break;
    case 1: // soft water pouch
        mb_ellipsoid(&m,V3(0,.085f,0),V3(.10f,.085f,.035f),16,10,body);
        mb_box(&m,V3(-.09f,0,-.024f),V3(.09f,.015f,.024f),seam);
        mb_cyl(&m,V3(.065f,.15f,0),V3(.065f,.19f,0),.019f,.019f,12,cap,cap,true);break;
    case 2: // reusable flattened flask
        mb_bevel(&m,V3(-.11f,0,-.055f),V3(.11f,.22f,.055f),.025f,body);
        mb_cyl(&m,V3(0,.22f,0),V3(0,.265f,0),.033f,.035f,16,seam,cap,true);break;
    case 3: // tall slim beverage can
        mb_cyl(&m,V3(0,0,0),V3(0,.24f,0),.051f,.051f,24,body,cap,true);
        mb_cyl(&m,V3(0,.24f,0),V3(0,.248f,0),.049f,.049f,24,cap,cap,true);
        mb_box(&m,V3(-.014f,.248f,-.009f),V3(.014f,.252f,.012f),seam);break;
    case 4: // wrapped snack bar
        mb_bevel(&m,V3(-.11f,0,-.045f),V3(.11f,.038f,.045f),.007f,body);
        for(int i=-1;i<=1;i+=2)mb_box(&m,V3(i*.10f-.009f,0,-.047f),V3(i*.10f+.009f,.038f,.047f),seam);break;
    case 5: // small sealed food cup
        mb_cyl(&m,V3(0,0,0),V3(0,.105f,0),.052f,.075f,24,body,body,true);
        mb_cyl(&m,V3(0,.105f,0),V3(0,.112f,0),.079f,.079f,24,cap,cap,true);break;
    case 6: // bread roll
        mb_ellipsoid(&m,V3(0,.055f,0),V3(.12f,.055f,.075f),18,12,body);
        for(int i=-1;i<=1;i++)mb_box(&m,V3(i*.045f-.006f,.097f,-.026f),V3(i*.045f+.006f,.101f,.026f),seam);break;
    default: // rectangular meal tray with sealed cover
        mb_bevel(&m,V3(-.13f,0,-.085f),V3(.13f,.055f,.085f),.014f,body);
        mb_box(&m,V3(-.125f,.055f,-.08f),V3(.125f,.061f,.08f),cap);
        mb_box(&m,V3(-.006f,.061f,-.075f),V3(.006f,.064f,.075f),seam);break;
    }return mb_upload(&m);
}
static Mesh item_model(int icon)
{
    MB m = { 0 };
    const RGBA body = rgba(0xf4f4f4, 0), seam = rgba(0x777777, 0);
    const RGBA metal = rgba(0xd9d9d9, 185), rubber = rgba(0x454545, 0);
    const RGBA glass = rgba(0xe9e9e9, 120);
#define BOX(x0,y0,z0,x1,y1,z1,c) mb_box(&m, V3(x0,y0,z0), V3(x1,y1,z1), c)
#define TUBE(x0,y0,z0,x1,y1,z1,r0,r1,c,cap) mb_cyl(&m, V3(x0,y0,z0), V3(x1,y1,z1), r0,r1,24,c,cap,true)
    switch (icon) {
    case ICON_CAN:
        TUBE(0,0.01f,0,0,0.23f,0,.092f,.092f,body,metal);
        for (int y = 0; y < 2; y++) {
            float h = 0.01f + y * 0.218f;
            TUBE(0,h,0,0,h+.012f,0,.098f,.098f,metal,metal);
        }
        BOX(-.025f,.235f,-.014f,.027f,.241f,.016f,seam);
        break;
    case ICON_BOTTLE:
        TUBE(0,0,0,0,.24f,0,.073f,.073f,glass,glass);
        TUBE(0,.24f,0,0,.30f,0,.073f,.031f,glass,glass);
        TUBE(0,.30f,0,0,.34f,0,.032f,.034f,seam,metal);
        for (int i = 0; i < 10; i++) {
            float a = i * PI / 5;
            Vector3 x = V3(cosf(a), 0, sinf(a)), z = V3(-sinf(a), 0, cosf(a));
            mb_obox(&m, V3(.033f*x.x,.321f,.033f*x.z), V3(.003f,.014f,.0035f), x, V3(0,1,0), z, metal);
        }
        TUBE(0,.08f,0,0,.17f,0,.076f,.076f,body,body);
        break;
    case ICON_CROSS:
        BOX(-.16f,0,-.11f,.16f,.15f,.11f,body);
        BOX(-.158f,.075f,-.112f,.158f,.093f,.112f,seam);
        for (int i = -1; i <= 1; i += 2)
            BOX(i*.102f-.019f,.066f,.11f,i*.102f+.019f,.112f,.123f,metal);
        TUBE(-.057f,.085f,.151f,.057f,.085f,.151f,.013f,.013f,seam,metal);
        BOX(-.066f,.068f,.105f,-.043f,.101f,.153f,seam);
        BOX(.043f,.068f,.105f,.066f,.101f,.153f,seam);
        BOX(-.062f,.151f,-.018f,.062f,.158f,.018f,metal);
        BOX(-.018f,.151f,-.058f,.018f,.158f,.058f,metal);
        break;
    case ICON_JERRY:
        mb_bevel(&m,V3(-.15f,0,-.09f),V3(.15f,.31f,.09f),.023f,body);
        BOX(-.105f,.31f,-.028f,-.065f,.375f,.028f,seam);
        BOX(.045f,.31f,-.028f,.081f,.375f,.028f,seam);
        BOX(-.105f,.361f,-.028f,.081f,.386f,.028f,body);
        TUBE(.108f,.31f,.018f,.126f,.36f,.018f,.035f,.035f,metal,seam);
        for (int i = 1; i <= 3; i++) BOX(-.105f,i*.072f,.09f,.105f,i*.072f+.014f,.099f,seam);
        break;
    case ICON_GEAR:
        TUBE(0,.015f,0,0,.092f,0,.135f,.135f,metal,body);
        TUBE(0,.092f,0,0,.112f,0,.052f,.052f,rubber,seam);
        for (int i = 0; i < 8; i++) {
            float a = i * PI / 4;
            Vector3 x = V3(cosf(a), 0, sinf(a)), z = V3(-sinf(a), 0, cosf(a));
            mb_obox(&m, V3(x.x*.142f,.052f,x.z*.142f), V3(.034f,.036f,.029f), x, V3(0,1,0), z, metal);
        }
        break;
    case ICON_WRENCH: {
        BOX(-.23f,.014f,-.029f,.19f,.067f,.029f,metal);
        TUBE(-.205f,.012f,0,-.205f,.079f,0,.064f,.064f,metal,body);
        BOX(.137f,.014f,-.073f,.22f,.075f,-.025f,metal);
        BOX(.137f,.014f,.025f,.22f,.075f,.073f,metal);
        break;
    }
    case ICON_BULLET:
        for (int i = -1; i <= 1; i++) {
            float x = i * .067f;
            TUBE(x,.025f,-.075f,x,.025f,.065f,.025f,.025f,metal,metal);
            TUBE(x,.025f,.065f,x,.025f,.108f,.025f,.009f,body,body);
        }
        break;
    case ICON_BAG:
        mb_ellipsoid(&m, V3(0,.13f,0), V3(.21f,.13f,.145f), 10, 6, body);
        BOX(-.175f,.06f,.07f,.175f,.15f,.145f,seam);
        BOX(-.025f,.061f,.145f,.025f,.137f,.152f,rubber);
        for (int i = -1; i <= 1; i += 2) {
            float x = i * .077f;
            TUBE(x,.05f,-.12f,x,.19f,-.158f,.025f,.024f,seam,rubber);
            TUBE(x,.19f,-.158f,x,.225f,-.09f,.024f,.02f,seam,rubber);
            BOX(x-.029f,.094f,-.168f,x+.029f,.126f,-.129f,metal);
        }
        break;
    case ICON_PLANK:
        for (int i = -1; i <= 1; i++) {
            TUBE(i*.09f,.048f,-.21f,i*.09f,.048f,.21f,.048f,.045f,seam,body);
        }
        TUBE(0,.119f,-.185f,0,.119f,.185f,.047f,.046f,body,seam);
        break;
    case ICON_COIN:
        for (int i = 0; i < 3; i++) {
            float x = i * .085f;
            TUBE(x,.005f,-x*.3f,x,.035f,-x*.3f,.066f,.066f,metal,body);
        }
        break;
    case ICON_TIRE:
        TUBE(0,.01f,0,0,.139f,0,.228f,.228f,rubber,rubber);
        TUBE(0,.139f,0,0,.16f,0,.149f,.149f,metal,metal);
        TUBE(0,.16f,0,0,.17f,0,.049f,.049f,seam,metal);
        for (int i = 0; i < 16; i++) {
            float a = i * PI / 8;
            Vector3 x = V3(cosf(a), 0, sinf(a)), z = V3(-sinf(a), 0, cosf(a));
            mb_obox(&m, V3(x.x*.222f,.075f,x.z*.222f), V3(.012f,.053f,.019f), x,V3(0,1,0),z,seam);
        }
        break;
    case ICON_BATTERY:
        BOX(-.145f,0,-.09f,.145f,.16f,.09f,body);
        BOX(-.15f,.15f,-.095f,.15f,.19f,.095f,rubber);
        for (int i = -1; i <= 1; i += 2) TUBE(i*.10f,.19f,0,i*.10f,.223f,0,.022f,.022f,metal,metal);
        break;
    case ICON_PILL:
        TUBE(0,0,0,0,.145f,0,.058f,.058f,body,metal);
        TUBE(0,.145f,0,0,.17f,0,.065f,.065f,seam,metal);
        for (int i = 0; i < 3; i++)
            mb_ellipsoid(&m, V3(.096f,.018f,i*.05f-.05f), V3(.029f,.018f,.014f), 6, 4, metal);
        break;
    case ICON_FLAME:
        BOX(-.058f,0,-.028f,.058f,.16f,.028f,body);
        BOX(-.06f,.16f,-.029f,.06f,.211f,.029f,metal);
        BOX(-.022f,.204f,-.026f,.047f,.23f,.026f,rubber);
        break;
    case ICON_MEAT:
        mb_ellipsoid(&m,V3(0,.055f,0),V3(.15f,.055f,.1f),10,5,body);
        mb_ellipsoid(&m,V3(.062f,.047f,.048f),V3(.045f,.044f,.031f),8,4,metal);
        break;
    case ICON_LEAF:
        mb_ellipsoid(&m,V3(0,.10f,0),V3(.09f,.10f,.089f),10,6,body);
        TUBE(0,.18f,0,.015f,.23f,0,.009f,.008f,seam,seam);
        break;
    case ICON_GUN:
        BOX(-.19f,.016f,-.04f,.19f,.084f,.04f,metal);
        BOX(.10f,.014f,-.108f,.169f,.068f,-.038f,rubber);
        break;
    default:
        BOX(-.126f,0,-.075f,.126f,.20f,.075f,body);
        BOX(-.125f,.164f,-.077f,.125f,.19f,.077f,seam);
        BOX(-.02f,.018f,.076f,.083f,.104f,.079f,metal);
        break;
    }
#undef TUBE
#undef BOX
    return mb_upload(&m);
}

static Mesh prop(int k)
{
    MB m = { 0 };
    switch (k) {
    case PROP_CRATE: {
        RGBA a = rgba(0x8a6a40, 0), b = rgba(0x6a4e2c, 0);
        mb_box(&m, V3(-0.4f, 0, -0.3f), V3(0.4f, 0.5f, 0.3f), a);
        for (int s = -1; s <= 1; s += 2) {
            mb_box(&m, V3(-0.42f, 0.0f, s * 0.3f - 0.02f), V3(0.42f, 0.06f, s * 0.3f + 0.02f), b);
            mb_box(&m, V3(-0.42f, 0.44f, s * 0.3f - 0.02f), V3(0.42f, 0.5f, s * 0.3f + 0.02f), b);
        }
        break;
    }
    case PROP_BAG:
        mb_ellipsoid(&m, V3(0, 0.15f, 0), V3(0.22f, 0.15f, 0.16f), 10, 6, rgba(0x4a5a3a, 0));
        mb_cyl(&m, V3(-0.1f, 0.28f, 0), V3(0.1f, 0.28f, 0), 0.02f, 0.02f, 6, rgba(0x2a2a2a, 0), rgba(0x2a2a2a, 0), true);
        break;
    case PROP_JERRY:
        mb_box(&m, V3(-0.09f, 0, -0.17f), V3(0.09f, 0.42f, 0.17f), rgba(0xb02020, 0));
        mb_box(&m, V3(-0.04f, 0.42f, -0.1f), V3(0.04f, 0.47f, 0.06f), rgba(0x801818, 0));
        mb_cyl(&m, V3(0, 0.42f, 0.11f), V3(0, 0.47f, 0.13f), 0.025f, 0.025f, 8, rgba(0x202020, 0), rgba(0x202020, 0), true);
        break;
    case PROP_FIRE: { // stones and logs
        for (int i = 0; i < 9; i++) {
            float a = i * 2 * PI / 9;
            mb_ellipsoid(&m, V3(cosf(a) * 0.45f, 0.05f, sinf(a) * 0.45f), V3(0.11f, 0.08f, 0.1f), 6, 4, rgba(0x6a6660, 0));
        }
        for (int i = 0; i < 4; i++) {
            float a = i * PI / 2 + 0.3f;
            mb_cyl(&m, V3(cosf(a) * 0.35f, 0.05f, sinf(a) * 0.35f), V3(cosf(a) * -0.05f, 0.25f, sinf(a) * -0.05f), 0.05f, 0.04f, 6, rgba(0x4a3220, 0), rgba(0x8a6a48, 0), true);
        }
        break;
    }
    case PROP_TENT: {
        RGBA c = rgba(0x3a6a8a, 0), d = rgba(0x2a4a60, 0);
        Vector3 in = V3(0, 0.5f, 0);
        mb_quad(&m, V3(-1.1f, 0, -1.3f), V3(-1.1f, 0, 1.3f), V3(0, 1.3f, 1.3f), V3(0, 1.3f, -1.3f), c, in);
        mb_quad(&m, V3(1.1f, 0, -1.3f), V3(1.1f, 0, 1.3f), V3(0, 1.3f, 1.3f), V3(0, 1.3f, -1.3f), c, in);
        mb_tri_flat(&m, V3(-1.1f, 0, -1.3f), V3(1.1f, 0, -1.3f), V3(0, 1.3f, -1.3f), d, in);
        mb_tri_flat(&m, V3(-1.1f, 0, 1.3f), V3(-0.15f, 0, 1.3f), V3(0, 1.3f, 1.3f), d, in);
        mb_tri_flat(&m, V3(1.1f, 0, 1.3f), V3(0.15f, 0, 1.3f), V3(0, 1.3f, 1.3f), d, in);
        break;
    }
    case PROP_DEER: { // a simple quadruped, built standing on y = 0 facing +z
        RGBA f = rgba(0x8a6040, 0), l = rgba(0xd8c8b0, 0), dk = rgba(0x2a1c14, 0);
        mb_ellipsoid(&m, V3(0, 0.95f, 0), V3(0.2f, 0.24f, 0.55f), 12, 8, f);
        mb_ellipsoid(&m, V3(0, 1.25f, 0.55f), V3(0.08f, 0.22f, 0.1f), 8, 6, f);
        mb_ellipsoid(&m, V3(0, 1.45f, 0.68f), V3(0.08f, 0.08f, 0.16f), 8, 6, f);
        mb_ellipsoid(&m, V3(0, 1.42f, 0.83f), V3(0.03f, 0.03f, 0.03f), 6, 4, dk);
        for (int s = -1; s <= 1; s += 2) {
            mb_ellipsoid(&m, V3(s * 0.07f, 1.54f, 0.62f), V3(0.05f, 0.08f, 0.02f), 6, 4, f);
            mb_cyl(&m, V3(s * 0.04f, 1.52f, 0.66f), V3(s * 0.16f, 1.8f, 0.6f), 0.012f, 0.008f, 5, dk, dk, true);
            mb_cyl(&m, V3(s * 0.12f, 1.68f, 0.62f), V3(s * 0.05f, 1.84f, 0.72f), 0.008f, 0.006f, 5, dk, dk, true);
            for (int e = -1; e <= 1; e += 2)
                mb_cyl(&m, V3(s * 0.11f, 0.85f, e * 0.38f), V3(s * 0.11f, 0.0f, e * 0.38f + 0.02f), 0.045f, 0.022f, 6, f, dk, true);
        }
        mb_ellipsoid(&m, V3(0, 1.05f, -0.55f), V3(0.06f, 0.08f, 0.05f), 6, 4, l);
        break;
    }
    case PROP_WOLF: {
        RGBA f = rgba(0x6a6460, 0), l = rgba(0xb0a898, 0), dk = rgba(0x1c1a18, 0);
        mb_ellipsoid(&m, V3(0, 0.62f, 0), V3(0.16f, 0.18f, 0.48f), 12, 8, f);
        mb_ellipsoid(&m, V3(0, 0.72f, 0.42f), V3(0.12f, 0.14f, 0.12f), 8, 6, f);
        mb_ellipsoid(&m, V3(0, 0.74f, 0.58f), V3(0.08f, 0.08f, 0.13f), 8, 6, f);
        mb_ellipsoid(&m, V3(0, 0.7f, 0.7f), V3(0.035f, 0.035f, 0.05f), 6, 4, dk);
        mb_ellipsoid(&m, V3(0, 0.6f, 0.5f), V3(0.09f, 0.06f, 0.1f), 8, 4, l);
        for (int s = -1; s <= 1; s += 2) {
            mb_cyl(&m, V3(s * 0.05f, 0.82f, 0.52f), V3(s * 0.07f, 0.95f, 0.5f), 0.035f, 0.005f, 4, f, f, true);
            for (int e = -1; e <= 1; e += 2)
                mb_cyl(&m, V3(s * 0.09f, 0.55f, e * 0.32f), V3(s * 0.09f, 0.0f, e * 0.32f + 0.03f), 0.04f, 0.025f, 6, f, dk, true);
        }
        mb_cyl(&m, V3(0, 0.66f, -0.45f), V3(0, 0.42f, -0.78f), 0.06f, 0.03f, 6, f, l, true);
        break;
    }
    case PROP_CORPSE: // a covered body: a tarp mound
        mb_ellipsoid(&m, V3(0, 0.1f, 0), V3(0.3f, 0.13f, 0.95f), 10, 6, rgba(0x3a4a3a, 0));
        break;
    case PROP_BARREL:
        mb_cyl(&m, V3(0, 0, 0), V3(0, 0.88f, 0), 0.29f, 0.29f, 14, rgba(0x2a5a7a, 0), rgba(0x244a62, 0), true);
        for (int k = 0; k < 2; k++) mb_cyl(&m, V3(0, 0.25f + k * 0.4f, 0), V3(0, 0.29f + k * 0.4f, 0), 0.3f, 0.3f, 14, rgba(0x1a3a52, 0), rgba(0x1a3a52, 0), false);
        break;
    case PROP_PUMP: {
        RGBA r = rgba(0xc02a20, 0), w = rgba(0xe8e4dc, 0), dk = rgba(0x202020, 0);
        mb_box(&m, V3(-0.35f, 0, -0.25f), V3(0.35f, 1.6f, 0.25f), r);
        mb_box(&m, V3(-0.3f, 1.0f, 0.25f), V3(0.3f, 1.45f, 0.27f), w);
        mb_box(&m, V3(-0.2f, 1.1f, 0.27f), V3(0.2f, 1.3f, 0.28f), dk);
        mb_box(&m, V3(-0.38f, 1.6f, -0.28f), V3(0.38f, 1.75f, 0.28f), w);
        mb_box(&m, V3(0.35f, 0.7f, -0.05f), V3(0.42f, 0.95f, 0.05f), dk);
        break;
    }
    case PROP_SIGN: { // a mileage sign on two posts
        RGBA g = rgba(0x1e6a3a, 0), p = rgba(0x9aa0a6, 0);
        mb_box(&m, V3(-1.4f, 1.6f, -0.03f), V3(1.4f, 2.6f, 0.03f), g);
        mb_box(&m, V3(-1.3f, 1.68f, 0.03f), V3(1.3f, 1.7f, 0.035f), rgba(0xf0f0f0, 0));
        mb_box(&m, V3(-1.3f, 2.5f, 0.03f), V3(1.3f, 2.52f, 0.035f), rgba(0xf0f0f0, 0));
        for (int s = -1; s <= 1; s += 2) mb_box(&m, V3(s * 1.0f - 0.04f, 0, -0.04f), V3(s * 1.0f + 0.04f, 1.6f, 0.04f), p);
        break;
    }
    }
    return mb_upload(&m);
}

// ---------------------------------------------------------------- animation

typedef struct { Vector3 r[B_N]; Vector3 hips; } Pose;   // euler xyz per bone, hips position

static void pose_zero(Pose *p) { memset(p, 0, sizeof *p); p->hips = bw[B_PELVIS]; }

static Quaternion eul(Vector3 e)
{
    Quaternion qx = QuaternionFromAxisAngle(V3(1, 0, 0), e.x), qy = QuaternionFromAxisAngle(V3(0, 1, 0), e.y);
    Quaternion qz = QuaternionFromAxisAngle(V3(0, 0, 1), e.z);
    return QuaternionMultiply(qy, QuaternionMultiply(qx, qz));
}

typedef void (*PoseFn)(float t, Pose *p);   // t in 0..1 over the clip

static void make_clip(int id, int frames, bool loop, PoseFn fn)
{
    Clip *c = &clips[id];
    c->frames = frames;
    c->fps = 30;
    c->loop = loop;
    c->rot = MemAlloc(frames * B_N * sizeof(Quaternion));
    c->hips = MemAlloc(frames * sizeof(Vector3));
    for (int f = 0; f < frames; f++) {
        Pose p;
        pose_zero(&p);
        fn(frames > 1 ? (float)f / (frames - 1) : 0, &p);
        for (int b = 0; b < B_N; b++) c->rot[f * B_N + b] = eul(p.r[b]);
        c->hips[f] = p.hips;
    }
}

#define TAU_ (2 * PI)
static float sn(float x) { return sinf(TAU_ * x); }
static float cs(float x) { return cosf(TAU_ * x); }
static float sm(float a, float b, float x) { float t = Clamp((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
static float bump(float a, float b, float x) { return sm(a, (a + b) * 0.5f, x) * (1 - sm((a + b) * 0.5f, b, x)); }

// arms resting down, a touch out from the body
static void arms_rest(Pose *p, float out)
{
    p->r[B_ARM_L].z = out; p->r[B_ARM_R].z = -out;
    p->r[B_FORE_L].x = -0.15f; p->r[B_FORE_R].x = -0.15f;
}

// leg with gait phase u (0..1): thigh swing amplitude a, knee lift k
static void leg(Pose *p, int side, float u, float a, float k, float stance_k)
{
    int th = side ? B_THIGH_R : B_THIGH_L, ca = side ? B_CALF_R : B_CALF_L, ft = side ? B_FOOT_R : B_FOOT_L;
    float thigh = -a * cs(u);                       // u = 0: leg forward
    float swing = fmaxf(0, -sn(u));                 // u in 0.5..1: swinging forward
    float knee = k * powf(swing, 1.2f) + stance_k * bump(0.0f, 0.3f, u);
    p->r[th].x = thigh - knee * 0.25f;
    p->r[ca].x = knee;
    p->r[ft].x = -(thigh - knee * 0.25f) - knee * 0.8f + 0.25f * bump(0.3f, 0.55f, u);
}

static void gait(float t, Pose *p, float a, float k, float arm, float bob, float lean, float stance_k)
{
    leg(p, 0, t, a, k, stance_k);
    leg(p, 1, t + 0.5f, a, k, stance_k);
    arms_rest(p, 0.08f);
    p->r[B_ARM_L].x = arm * cs(t + 0.5f) * -1;
    p->r[B_ARM_R].x = arm * cs(t) * -1;
    p->r[B_FORE_L].x = -0.25f - arm * 0.6f * (0.5f + 0.5f * cs(t + 0.5f));
    p->r[B_FORE_R].x = -0.25f - arm * 0.6f * (0.5f + 0.5f * cs(t));
    p->r[B_PELVIS].y = 0.12f * a * cs(t);
    p->r[B_CHEST].y = -0.16f * a * cs(t);
    p->r[B_SP1].x = lean * 0.5f; p->r[B_SP2].x = lean * 0.3f; p->r[B_CHEST].x = lean * 0.2f;
    p->r[B_NECK].x = -lean * 0.6f;
    p->r[B_PELVIS].z = 0.04f * a * sn(t);
    p->hips.y = bw[B_PELVIS].y - bob * (0.5f + 0.5f * cs(2 * t)) - bob * 0.3f;
}

static void c_idle(float t, Pose *p)
{
    arms_rest(p, 0.07f);
    float b = sn(t);
    p->r[B_CHEST].x = 0.02f * b; p->r[B_NECK].x = -0.02f * b;
    p->r[B_ARM_L].x = 0.03f * b; p->r[B_ARM_R].x = 0.03f * b;
    p->r[B_HEAD].y = 0.15f * sn(t * 0.5f + 0.2f) * bump(0.2f, 0.9f, t);
    p->r[B_THIGH_L].z = 0.04f; p->r[B_THIGH_R].z = -0.02f; p->r[B_FOOT_L].z = -0.04f;
    p->hips.y -= 0.005f + 0.004f * b;
}
static void c_walk(float t, Pose *p) { gait(t, p, 0.38f, 0.9f, 0.32f, 0.02f, 0.03f, 0.15f); }
static void c_jog(float t, Pose *p)
{
    gait(t, p, 0.55f, 1.5f, 0.55f, 0.04f, 0.12f, 0.35f);
    p->r[B_FORE_L].x = -1.3f; p->r[B_FORE_R].x = -1.3f;
}
static void c_sprint(float t, Pose *p)
{
    gait(t, p, 0.75f, 1.9f, 0.85f, 0.05f, 0.25f, 0.4f);
    p->r[B_FORE_L].x = -1.5f; p->r[B_FORE_R].x = -1.5f;
}
static void c_crouch_walk(float t, Pose *p)
{
    gait(t, p, 0.35f, 0.6f, 0.15f, 0.015f, 0.45f, 0.1f);
    p->r[B_THIGH_L].x -= 0.9f; p->r[B_THIGH_R].x -= 0.9f;
    p->r[B_CALF_L].x += 1.3f; p->r[B_CALF_R].x += 1.3f;
    p->r[B_FOOT_L].x -= 0.4f; p->r[B_FOOT_R].x -= 0.4f;
    p->hips.y -= 0.3f;
    p->r[B_ARM_L].x = -0.4f; p->r[B_ARM_R].x = -0.4f; p->r[B_FORE_L].x = -0.9f; p->r[B_FORE_R].x = -0.9f;
}
static void squat(Pose *p, float k)
{
    p->r[B_THIGH_L].x = -1.1f * k; p->r[B_THIGH_R].x = -1.1f * k;
    p->r[B_CALF_L].x = 1.9f * k; p->r[B_CALF_R].x = 1.9f * k;
    p->r[B_FOOT_L].x = -0.8f * k; p->r[B_FOOT_R].x = -0.8f * k;
    p->r[B_SP1].x = 0.45f * k;
    p->hips.y = bw[B_PELVIS].y - 0.42f * k;
}
static void c_jump_start(float t, Pose *p)
{
    float k = bump(0, 1.4f, t);
    squat(p, k * 0.6f);
    arms_rest(p, 0.1f);
    p->r[B_ARM_L].x = 0.6f * k - 0.8f * sm(0.5f, 1, t); p->r[B_ARM_R].x = p->r[B_ARM_L].x;
}
static void c_jump_loop(float t, Pose *p)
{
    arms_rest(p, 0.5f);
    p->r[B_ARM_L].x = -0.7f; p->r[B_ARM_R].x = -0.6f;
    p->r[B_THIGH_L].x = -0.9f; p->r[B_CALF_L].x = 1.2f; p->r[B_THIGH_R].x = -0.2f; p->r[B_CALF_R].x = 0.6f;
    p->r[B_SP1].x = 0.1f + 0.03f * sn(t);
}
static void c_jump_land(float t, Pose *p)
{
    float k = 1 - sm(0.15f, 1, t);
    squat(p, k * 0.5f);
    arms_rest(p, 0.2f + 0.3f * k);
    p->r[B_ARM_L].x = -0.5f * k; p->r[B_ARM_R].x = -0.5f * k;
}
static void c_death(float t, Pose *p)
{
    float k = sm(0, 0.6f, t);
    squat(p, 0.7f * k);
    p->r[B_SP1].x = 0.8f * k; p->r[B_HEAD].x = 0.5f * k;
    arms_rest(p, 0.3f * k);
    p->hips.y = bw[B_PELVIS].y - 0.75f * k;
}
static void drive_pose(Pose *p, float steer)
{
    p->hips.y = 0.73f;
    p->r[B_THIGH_L].x = -1.5f; p->r[B_THIGH_R].x = -1.5f; p->r[B_THIGH_L].z = 0.08f; p->r[B_THIGH_R].z = -0.08f;
    p->r[B_CALF_L].x = 1.35f; p->r[B_CALF_R].x = 1.25f;
    p->r[B_FOOT_L].x = 0.1f; p->r[B_FOOT_R].x = 0.15f;
    p->r[B_SP1].x = -0.12f;
    p->r[B_ARM_L].x = -1.05f + steer * 0.2f; p->r[B_ARM_R].x = -1.05f - steer * 0.2f;
    p->r[B_ARM_L].z = 0.2f; p->r[B_ARM_R].z = -0.2f;
    p->r[B_FORE_L].x = -0.55f; p->r[B_FORE_R].x = -0.55f;
    p->r[B_FORE_L].z = -0.35f; p->r[B_FORE_R].z = 0.35f;
}
static void c_drive(float t, Pose *p) { drive_pose(p, 0.15f * sn(t)); p->r[B_HEAD].y = 0.08f * sn(t * 2); }
static void c_hit_chest(float t, Pose *p)
{
    float k = bump(0, 1, t);
    arms_rest(p, 0.15f + 0.3f * k);
    p->r[B_SP1].x = -0.25f * k; p->r[B_CHEST].x = -0.3f * k; p->r[B_HEAD].x = 0.3f * k;
    p->r[B_ARM_L].x = 0.3f * k; p->r[B_ARM_R].x = 0.3f * k;
}
static void c_hit_head(float t, Pose *p)
{
    float k = bump(0, 1, t);
    arms_rest(p, 0.1f);
    p->r[B_NECK].x = -0.5f * k; p->r[B_HEAD].y = 0.5f * k; p->r[B_CHEST].x = -0.15f * k;
    p->r[B_ARM_R].x = -1.2f * k; p->r[B_FORE_R].x = -1.6f * k;
}
// gun poses: right arm carries the gun forward, the left supports it
static void gun_arms(Pose *p, float up, float k)
{
    p->r[B_ARM_R].x = -0.6f - 0.95f * up; p->r[B_ARM_R].z = 0.12f * up; p->r[B_ARM_R].y = 0.0f;
    p->r[B_FORE_R].x = -0.75f + 0.65f * up;
    p->r[B_HAND_R].x = 0.3f - 0.3f * up;
    p->r[B_ARM_L].x = -0.5f - 0.95f * up * k; p->r[B_ARM_L].z = -0.35f * up * k; p->r[B_ARM_L].y = 0.3f * up * k;
    p->r[B_FORE_L].x = -0.9f + 0.3f * up * k; p->r[B_FORE_L].z = -0.3f * k;
    p->r[B_CHEST].y = 0.15f * up; p->r[B_NECK].y = -0.12f * up;
}
static void c_pistol_idle(float t, Pose *p) { arms_rest(p, 0.08f); gun_arms(p, 0.0f, 0.6f); p->r[B_CHEST].x = 0.02f * sn(t); }
static void c_pistol_aim(float t, Pose *p) { arms_rest(p, 0.0f); gun_arms(p, 1.0f, 1.0f); p->r[B_CHEST].x = 0.01f * sn(t); }
static void c_pistol_shoot(float t, Pose *p)
{
    gun_arms(p, 1.0f, 1.0f);
    float k = bump(0, 0.8f, t);
    p->r[B_ARM_R].x -= 0.25f * k; p->r[B_FORE_R].x -= 0.3f * k; p->r[B_HAND_R].x -= 0.3f * k; p->r[B_CHEST].x = -0.06f * k;
}
static void c_pistol_reload(float t, Pose *p)
{
    gun_arms(p, 1 - bump(0.05f, 0.95f, t), 1);
    float k = bump(0.05f, 0.95f, t);
    p->r[B_ARM_R].x = Lerp(p->r[B_ARM_R].x, -0.35f, k); p->r[B_FORE_R].x = Lerp(p->r[B_FORE_R].x, -1.5f, k);
    p->r[B_ARM_L].x = Lerp(p->r[B_ARM_L].x, -0.2f - 0.4f * bump(0.3f, 0.7f, t), k);
    p->r[B_FORE_L].x = Lerp(p->r[B_FORE_L].x, -1.6f, k);
    p->r[B_HEAD].x = 0.35f * k;
}
static void c_punch_jab(float t, Pose *p)
{
    arms_rest(p, 0.1f);
    float k = bump(0.1f, 0.6f, t), g = 1 - bump(0.6f, 1.6f, t) * 0;
    p->r[B_ARM_L].x = -0.9f - 0.6f * k; p->r[B_FORE_L].x = -1.6f + 1.5f * k;
    p->r[B_ARM_R].x = -0.7f * g; p->r[B_FORE_R].x = -1.9f * g;
    p->r[B_CHEST].y = -0.3f * k; p->r[B_PELVIS].y = -0.1f * k;
    p->r[B_THIGH_L].x = -0.2f; p->r[B_CALF_L].x = 0.25f;
}
static void c_punch_cross(float t, Pose *p)
{
    arms_rest(p, 0.1f);
    float k = bump(0.15f, 0.65f, t);
    p->r[B_ARM_R].x = -0.9f - 0.65f * k; p->r[B_FORE_R].x = -1.6f + 1.5f * k;
    p->r[B_ARM_L].x = -0.7f; p->r[B_FORE_L].x = -1.9f;
    p->r[B_CHEST].y = 0.4f * k; p->r[B_PELVIS].y = 0.15f * k;
    p->r[B_THIGH_R].x = 0.2f; p->r[B_CALF_R].x = 0.2f;
}
static void c_cower(float t, Pose *p)
{
    squat(p, 0.85f);
    p->r[B_SP1].x = 0.6f; p->r[B_CHEST].x = 0.3f; p->r[B_HEAD].x = 0.4f;
    p->r[B_ARM_L].x = -2.4f; p->r[B_ARM_R].x = -2.4f; p->r[B_ARM_L].z = -0.3f; p->r[B_ARM_R].z = 0.3f;
    p->r[B_FORE_L].x = -1.9f; p->r[B_FORE_R].x = -1.9f;
    p->hips.y += 0.01f * sn(t * 3);
}
static void c_roll(float t, Pose *p)
{
    float k = bump(0, 1, t);
    squat(p, 0.9f * k);
    p->r[B_PELVIS].x = TAU_ * sm(0.1f, 0.85f, t);
    p->r[B_SP1].x = 0.6f * k; p->r[B_HEAD].x = 0.5f * k;
    p->r[B_ARM_L].x = -1.2f * k; p->r[B_ARM_R].x = -1.2f * k; p->r[B_FORE_L].x = -1.5f * k; p->r[B_FORE_R].x = -1.5f * k;
    p->hips.y = bw[B_PELVIS].y - 0.55f * k;
}
static void c_interact(float t, Pose *p)
{
    float k = bump(0, 1, t);
    arms_rest(p, 0.1f);
    p->r[B_SP1].x = 0.5f * k; p->r[B_SP2].x = 0.3f * k; p->r[B_NECK].x = 0.2f * k;
    p->r[B_THIGH_L].x = -0.35f * k; p->r[B_CALF_L].x = 0.6f * k; p->r[B_THIGH_R].x = -0.2f * k; p->r[B_CALF_R].x = 0.45f * k;
    p->r[B_FOOT_L].x = -0.25f * k; p->r[B_FOOT_R].x = -0.25f * k;
    p->hips.y -= 0.1f * k;
    float rum = 0.25f * sn(t * 5) * k;
    p->r[B_ARM_R].x = -1.0f * k + rum; p->r[B_FORE_R].x = -0.6f * k;
    p->r[B_ARM_L].x = -0.9f * k - rum; p->r[B_FORE_L].x = -0.7f * k;
}
static void c_talk(float t, Pose *p)
{
    arms_rest(p, 0.1f);
    p->r[B_ARM_R].x = -0.5f - 0.2f * sn(t * 2); p->r[B_FORE_R].x = -1.2f - 0.3f * sn(t * 3 + 0.2f);
    p->r[B_ARM_L].x = -0.2f * bump(0.3f, 0.8f, t); p->r[B_FORE_L].x = -0.6f * bump(0.3f, 0.8f, t) - 0.15f;
    p->r[B_HEAD].x = 0.06f * sn(t * 4); p->r[B_HEAD].y = 0.15f * sn(t);
    p->r[B_THIGH_L].z = 0.05f;
}

static void build_clips(void)
{
    // walk 1.2 m/s, jog 3.0, sprint 4.4, crouch 1.0: the cycle lengths match those speeds
    make_clip(A_IDLE, 91, true, c_idle);
    make_clip(A_WALK, 34, true, c_walk);
    make_clip(A_JOG, 21, true, c_jog);
    make_clip(A_SPRINT, 19, true, c_sprint);
    make_clip(A_JUMP_START, 9, false, c_jump_start);
    make_clip(A_JUMP_LOOP, 19, true, c_jump_loop);
    make_clip(A_JUMP_LAND, 13, false, c_jump_land);
    make_clip(A_DEATH, 37, false, c_death);
    make_clip(A_DRIVE, 61, true, c_drive);
    make_clip(A_HIT_CHEST, 13, false, c_hit_chest);
    make_clip(A_HIT_HEAD, 13, false, c_hit_head);
    make_clip(A_PISTOL_IDLE, 61, true, c_pistol_idle);
    make_clip(A_PISTOL_AIM, 61, true, c_pistol_aim);
    make_clip(A_PISTOL_SHOOT, 7, false, c_pistol_shoot);
    make_clip(A_PISTOL_RELOAD, 37, false, c_pistol_reload);
    make_clip(A_PUNCH_JAB, 13, false, c_punch_jab);
    make_clip(A_PUNCH_CROSS, 15, false, c_punch_cross);
    make_clip(A_COWER, 61, true, c_cower);
    make_clip(A_ROLL, 25, false, c_roll);
    make_clip(A_INTERACT, 31, false, c_interact);
    make_clip(A_TALK, 91, true, c_talk);
    make_clip(A_CROUCH_WALK, 28, true, c_crouch_walk);
}

typedef struct { float hem, waist, flare, middle, sleeve; int trim; } DressShape;
static const DressShape dress_shapes[20]={
    {.58,1.07,.25,.20,.07,1},{.77,1.06,.19,.16,.05,0},{.39,1.09,.24,.19,.20,2},
    {.68,1.08,.14,.27,.10,0},{.46,1.06,.31,.23,.07,2},{.68,1.12,.23,.17,0,1},
    {.65,1.10,.22,.17,.08,3},{.61,1.05,.22,.15,.13,4},{.43,1.26,.24,.19,.08,1},
    {.74,1.08,.17,.14,.10,5},{.32,1.10,.26,.18,0,4},{.62,1.10,.28,.18,.105,1},
    {.71,1.07,.19,.17,0,3},{.30,1.11,.32,.14,.06,0},{.78,1.12,.17,.175,.16,0},
    {.70,1.08,.26,.20,.145,4},{.49,1.06,.32,.18,.02,2},{.37,1.11,.39,.28,.11,5},
    {.67,1.05,.21,.18,.175,3},{.49,1.12,.23,.20,.24,4}
};
typedef struct { float brim, crown, high, taper, bill; int shape; } HatShape;
static const HatShape hats[20]={
    {.199,.105,.11,.78,0,1},{.218,.108,.08,.85,0,1},{.154,.108,.125,.76,0,2},
    {.143,.108,.105,.46,0,3},{.146,.102,.182,1.02,0,2},{.243,.106,.071,.74,0,0},
    {.18,.108,.085,1,0,2},{.154,.107,.105,.92,0,4},{.13,.105,.13,.60,0,4},
    {0,.102,.094,.53,0,3},{0,.105,.124,.54,0,5},{0,.129,.048,.84,0,6},
    {0,.108,.04,.56,.062,6},{0,.105,.092,.55,.09,3},{0,.11,.105,.84,.09,2},
    {0,.104,.028,1,.12,2},{.126,.111,.102,.71,.038,3},{.176,.114,.084,.76,.04,4},
    {.112,.102,.192,1.33,0,5},{.193,.11,.096,.73,0,7}
};

static void garment_geometry(MB *m,const Garment *g)
{
    int region=g->group==GARMENT_HAT?R_HAIR:R_SHIRT;
    RGBA fabric=m->skin?reg(region):rgba(0xf4f4f4,0);
    RGBA trim=m->skin?reg(R_SHOES):rgba(0x999999,0);
    if(g->group==GARMENT_HAT){
        const HatShape *s=&hats[g->style];
        skin_to(B_HEAD,B_HEAD,0);
        float y=1.78f;
        if(s->brim){
            if(s->shape==1 || s->shape==7){
                int corners=s->shape==7?6:16;
                for(int i=0;i<corners;i++){
                    float a=i*2*PI/corners,b=(i+1)*2*PI/corners;
                    float h0=s->shape==7?.044f*(i%2==0):.042f*cosf(a)*cosf(a);
                    float h1=s->shape==7?.044f*((i+1)%2==0):.042f*cosf(b)*cosf(b);
                    mb_quad(m,V3(cosf(a)*s->crown,y,sinf(a)*s->crown),V3(cosf(a)*s->brim,y+h0,sinf(a)*s->brim),
                            V3(cosf(b)*s->brim,y+h1,sinf(b)*s->brim),V3(cosf(b)*s->crown,y,sinf(b)*s->crown),fabric,V3(0,y-.2f,0));
                }
            } else mb_cyl(m,V3(0,y-.018f,0),V3(0,y+.008f,0),s->brim,s->shape==4?s->crown:s->brim,18,fabric,trim,true);
        }
        if(s->shape==3 || s->shape==5 || s->shape==6)
            mb_ellipsoid(m,V3(0,y+s->high*.29f,.005f),V3(s->crown,s->high*.72f,s->crown*1.06f),14,7,fabric);
        else mb_cyl(m,V3(0,y,0),V3(0,y+s->high,0),s->crown,s->crown*s->taper,16,fabric,fabric,true);
        if(s->shape!=6) mb_cyl(m,V3(0,y+.012f,0),V3(0,y+.025f,0),s->crown*1.015f,s->crown*1.012f,16,trim,trim,true);
        if(s->bill) mb_ellipsoid(m,V3(0,y-.012f,.081f+s->bill*.45f),V3(.102f,.020f,s->bill),14,6,fabric);
        if(s->shape==5) mb_ellipsoid(m,V3(0,y+s->high+.028f,0),V3(.037f,.039f,.037f),10,6,trim);
        return;
    }
    if(g->group==GARMENT_JACKET){
        skin_to(B_CHEST,B_SP2,.25f);
        mb_ellipsoid(m,V3(0,1.30f,0),V3(.204f,.226f,.123f),16,10,fabric);
        mb_box(m,V3(-.012f,1.12f,.112f),V3(.012f,1.49f,.132f),trim);
        return;
    }
    const DressShape *s=&dress_shapes[g->style];
    float mid=s->hem+(s->waist-s->hem)*.53f;
    skin_to(B_PELVIS,B_PELVIS,0);
    mb_cyl(m,V3(0,s->hem,0),V3(0,mid,0),s->flare,s->middle,20,fabric,trim,true);
    mb_cyl(m,V3(0,mid,0),V3(0,s->waist,0),s->middle,.146f,20,fabric,fabric,true);
    skin_to(B_CHEST,B_SP2,.24f);
    mb_ellipsoid(m,V3(0,(s->waist+1.50f)*.5f,0),V3(.177f,(1.52f-s->waist)*.53f,.128f),16,8,fabric);
    if(s->sleeve>0) for(int side=-1;side<=1;side+=2){
        int bone=side>0?B_ARM_L:B_ARM_R;
        skin_to(bone,bone,0);
        mb_cyl(m,V3(side*.163f,1.47f,0),V3(side*.204f,1.47f-s->sleeve,0),.068f,.052f,10,fabric,trim,true);
    }
    skin_to(B_PELVIS,B_PELVIS,0);
    if(s->trim==1 || s->trim==4)
        mb_cyl(m,V3(0,s->waist-.035f,0),V3(0,s->waist-.008f,0),.155f,.153f,20,trim,trim,true);
    if(s->trim==2 || s->trim==5)
        for(int j=0;j<(s->trim==2?3:1);j++){
            float t=.25f+j*.23f,h=Lerp(s->hem,s->waist,t),r=Lerp(s->flare,.146f,t)+.019f;
            mb_cyl(m,V3(0,h,0),V3(0,h+.072f,0),r,r-.027f,18,fabric,trim,true);
        }
    if(s->trim==3){
        skin_to(B_CHEST,B_SP2,.24f);
        mb_box(m,V3(-.08f,1.13f,.118f),V3(.08f,1.41f,.138f),trim);
    }
}

static Mesh crop_mesh(int style)
{
    MB m={0}; RGBA v=rgba(0xf5f5e0,0),leaf=rgba(0x729451,0);
    if(style==1 || style==8 || style==10){
        mb_cyl(&m,V3(0,.012f,0),V3(0,.23f,0),.012f,style==1?.055f:.074f,12,v,v,true);
        for(int j=-1;j<=1;j++)mb_ellipsoid(&m,V3(j*.036f,.251f,0),V3(.029f,.053f,.014f),8,5,leaf);
    } else if(style==4 || style==13 || style==0){
        Vector3 r=style==0?V3(.031f,.035f,.155f):V3(.055f,.062f,.14f);
        mb_ellipsoid(&m,V3(0,.061f,0),r,14,8,v);
        if(style==4) for(int i=0;i<8;i++) mb_ellipsoid(&m,V3(0,.113f,i*.022f-.077f),V3(.031f,.018f,.016f),7,5,v);
    } else if(style==7 || style==11 || style==15){
        for(int j=0;j<(style==15?8:6);j++){
            float a=j*2*PI/8;
            mb_ellipsoid(&m,V3(.074f*cosf(a),.076f,.074f*sinf(a)),V3(.064f,.038f,.055f),8,5,style==15?v:leaf);
        }
        mb_ellipsoid(&m,V3(0,.095f,0),V3(.064f,.057f,.064f),10,6,v);
    } else {
        float r=style==9?.15f:style==12?.047f:.079f;
        int lobes=style==9?8:style==5||style==14?4:1;
        for(int j=0;j<lobes;j++){
            float a=j*2*PI/lobes,d=lobes==1?0:r*.40f;
            mb_ellipsoid(&m,V3(cosf(a)*d,r*.76f,sinf(a)*d),V3(r*.83f,r*.76f,r*.78f),12,7,v);
        }
        if(style!=2)mb_cyl(&m,V3(0,r*1.42f,0),V3(.019f,r*1.81f,0),.013f,.01f,8,leaf,leaf,true);
    }
    return mb_upload(&m);
}

static Mesh repair_mesh(int style)
{
    MB m={0}; RGBA steel=rgba(0xf1f1f1,175),dark=rgba(0x54545a,0),cap=rgba(0xa5a5a5,120);
    if(style==4 || style==8 || style==15 || style==18 || style==19){
        float radius=style==4?.143f:style==18?.202f:.168f;
        int spokes=style==19?5:style==4||style==18?12:6;
        for(int j=0;j<spokes;j++){
            float a=j*2*PI/spokes,b=(j+1)*2*PI/spokes;
            Vector3 u=V3(cosf(a)*radius,.033f,sinf(a)*radius), v=V3(cosf(b)*radius,.033f,sinf(b)*radius);
            if(style!=19) mb_cyl(&m,u,v,style==18?.029f:.019f,.018f,7,style==4||style==18?dark:steel,cap,true);
            if(style==8||style==15||style==19)mb_cyl(&m,V3(0,.042f,0),u,.023f,.026f,6,steel,cap,true);
        }
        if(style!=4 && style!=18)mb_cyl(&m,V3(0,.005f,0),V3(0,.089f,0),.058f,.058f,12,cap,steel,true);
    } else if(style==5 || style==9 || style==11 || style==16 || style==22){
        mb_box(&m,V3(-.15f,0,-.085f),V3(.15f,.14f,.085f),style==16?dark:steel);
        for(int j=0;j<9;j++){
            float x=-.13f+j*.032f;
            mb_box(&m,V3(x,.141f,-.081f),V3(x+.011f,.159f,.081f),dark);
        }
        if(style==9)for(int j=-1;j<=1;j+=2)mb_cyl(&m,V3(j*.125f,.11f,.04f),V3(j*.125f,.23f,.04f),.024f,.021f,8,steel,cap,true);
    } else if(style==14 || style==20){
        int n=style==20?2:1;
        for(int c=0;c<n;c++)for(int j=0;j<9;j++){
            float a=j*.31f,b=(j+1)*.31f,r=.10f+c*.05f;
            mb_cyl(&m,V3(cosf(a)*r,.04f,sinf(a)*r),V3(cosf(b)*r,.04f,sinf(b)*r),.016f,.016f,7,dark,cap,true);
        }
    } else {
        int n=style==12?4:style==13?2:style==21?3:1;
        for(int j=0;j<n;j++){
            float x=(j-(n-1)*.5f)*.075f, r=n>1?.023f:.066f;
            float h=style==17?.26f:.075f+(style%6)*.022f;
            mb_cyl(&m,V3(x,.008f,0),V3(x,h,0),r,r,12,style==17?dark:steel,cap,true);
            mb_cyl(&m,V3(x,h,0),V3(x,h+.047f,0),r*.65f,r*.47f,8,dark,steel,true);
            if(style<4) mb_box(&m,V3(-.092f,.015f,-.080f),V3(.093f,.056f,.080f),cap);
        }
    }
    return mb_upload(&m);
}

static Mesh garden_tool(int k)
{
    MB m={0};
    RGBA metal=rgba(0xdadada,150), wood=rgba(0xa99673,0), plastic=rgba(0xf5f5f5,0);
    if(k==0 || k==3){
        float length=k==0?.46f:.24f;
        mb_cyl(&m,V3(0,.025f,-length),V3(0,.042f,.075f),.019f,.015f,9,wood,metal,true);
        mb_box(&m,V3(-.074f,.014f,.06f),V3(.074f,.035f,.137f),metal);
        if(k==0)mb_box(&m,V3(-.074f,.031f,.114f),V3(.074f,.094f,.137f),metal);
        else mb_ellipsoid(&m,V3(0,.023f,.15f),V3(.063f,.014f,.092f),11,6,metal);
    }else if(k==1){
        mb_cyl(&m,V3(0,0,0),V3(0,.214f,0),.104f,.087f,16,plastic,metal,true);
        mb_cyl(&m,V3(.08f,.10f,0),V3(.254f,.226f,0),.027f,.018f,10,plastic,metal,true);
        mb_cyl(&m,V3(.24f,.216f,0),V3(.274f,.244f,0),.034f,.034f,10,metal,metal,true);
        for(int i=0;i<8;i++){
            float a=i*PI/8,b=(i+1)*PI/8;
            mb_cyl(&m,V3(-.058f-.091f*sinf(a),.112f-.077f*cosf(a),0),V3(-.058f-.091f*sinf(b),.112f-.077f*cosf(b),0),.018f,.018f,7,plastic,plastic,true);
        }
    }else{
        mb_ellipsoid(&m,V3(0,.095f,0),V3(.14f,.095f,.107f),13,8,wood);
        mb_cyl(&m,V3(0,.168f,0),V3(0,.212f,0),.061f,.039f,10,wood,plastic,true);
    }
    return mb_upload(&m);
}

extern Mesh furniture_mesh[14],nomad_mesh[12],decor_mesh[8];
static Mesh decor_model(int id){
    MB m={0};RGBA fabric=rgba(0xd0c3ae,0),dark=rgba(0x544b43,0),cream=rgba(0xf2eee0,0),metal=rgba(0x99a2a6,0),wood=rgba(0xa98a65,0);
    if(id==0){ // woven rug with edge stitching and raised bands
        mb_bevel(&m,V3(-.28f,0,-.47f),V3(.28f,.018f,.47f),.005f,fabric);
        for(int i=0;i<12;i++){float z=-.44f+i*.08f;mb_box(&m,V3(-.27f,.018f,z),V3(.27f,.022f,z+.015f),i%3==0?dark:wood);}
        for(int x=0;x<18;x++){float a=-.26f+x*.03f;mb_box(&m,V3(a,0,-.51f),V3(a+.012f,.009f,-.46f),fabric);mb_box(&m,V3(a,0,.46f),V3(a+.012f,.009f,.51f),fabric);}
    }else if(id==1){ // folded fabric curtain with rod and seams
        for(int i=0;i<10;i++){float x=-.25f+i*.05f;mb_bevel(&m,V3(x,0,-.015f),V3(x+.046f,.54f,.025f+(i%2)*.02f),.008f,fabric);}
        mb_cyl(&m,V3(-.29f,.56f,0),V3(.29f,.56f,0),.016f,.016f,12,metal,metal,true);
    }else if(id==2){ // cushion
        mb_bevel(&m,V3(-.17f,0,-.15f),V3(.17f,.12f,.15f),.047f,fabric);
        mb_bevel(&m,V3(-.15f,.045f,-.145f),V3(.15f,.065f,.145f),.008f,cream);
    }else if(id==3){ // kettle with lid, spout and arched handle
        mb_ellipsoid(&m,V3(0,.10f,0),V3(.105f,.10f,.105f),16,10,metal);
        mb_cyl(&m,V3(0,.17f,0),V3(0,.205f,0),.064f,.05f,16,metal,dark,true);
        mb_cyl(&m,V3(.075f,.095f,0),V3(.18f,.17f,0),.034f,.016f,12,metal,metal,true);
        for(int i=0;i<10;i++){float a=PI*i/10,b=PI*(i+1)/10;mb_cyl(&m,V3(cosf(a)*.10f,.14f+sinf(a)*.11f,0),V3(cosf(b)*.10f,.14f+sinf(b)*.11f,0),.012f,.012f,8,dark,dark,true);}
    }else if(id==4){ // glazed ceramic bowl
        mb_cyl(&m,V3(0,0,0),V3(0,.075f,0),.075f,.13f,24,cream,cream,true);
        mb_cyl(&m,V3(0,.074f,0),V3(0,.080f,0),.13f,.13f,24,metal,cream,true);
    }else if(id==5){ // book and pages
        mb_bevel(&m,V3(-.10f,0,-.14f),V3(.10f,.032f,.14f),.004f,dark);
        mb_box(&m,V3(-.092f,.006f,-.132f),V3(.098f,.026f,.132f),cream);
        mb_box(&m,V3(-.102f,0,-.14f),V3(-.089f,.032f,.14f),wood);
        mb_box(&m,V3(-.065f,.032f,-.09f),V3(.065f,.034f,.06f),fabric);
    }else if(id==6){ // tall vase
        mb_ellipsoid(&m,V3(0,.105f,0),V3(.082f,.105f,.082f),16,10,cream);
        mb_cyl(&m,V3(0,.17f,0),V3(0,.25f,0),.042f,.055f,18,cream,metal,true);
    }else{ // woven basket with bands and handles
        mb_bevel(&m,V3(-.16f,0,-.12f),V3(.16f,.17f,.12f),.024f,wood);
        for(int j=0;j<5;j++){float y=.022f+j*.03f;mb_box(&m,V3(-.15f,y,-.124f),V3(.15f,y+.009f,-.119f),dark);mb_box(&m,V3(-.15f,y,.119f),V3(.15f,y+.009f,.124f),dark);}
        for(int s=-1;s<=1;s+=2)mb_box(&m,V3(s*.15f-.012f,.12f,-.055f),V3(s*.15f+.012f,.21f,.055f),fabric);
    }return mb_upload(&m);
}
static Mesh nomad_object(int id){
    MB m={0};RGBA metal=rgba(0x909c9c,0),dark=rgba(0x323b3c,0),cream=rgba(0xe6dfca,0),wood=rgba(0x987252,0),leaf=rgba(0x589459,0),blue=rgba(0x244d78,0);
    if(id==0||id==2||id==4){float h=id==0?.11f:id==2?.24f:.35f,r=id==0?.054f:id==2?.11f:.19f;mb_cyl(&m,V3(0,0,0),V3(0,h,0),r*.82f,r,20,id==0?cream:metal,dark,true);mb_box(&m,V3(r,.035f,-.025f),V3(r+.045f,h*.8f,.025f),dark);}
    else if(id==1){mb_cyl(&m,V3(0,0,0),V3(0,.038f,0),.14f,.17f,24,dark,metal,true);mb_box(&m,V3(.12f,.02f,-.018f),V3(.35f,.055f,.018f),dark);}
    else if(id==3){mb_box(&m,V3(-.45f,0,-.28f),V3(.45f,.045f,.28f),metal);for(int x=0;x<6;x++)for(int z=0;z<4;z++)mb_box(&m,V3(-.43f+x*.143f,.045f,-.26f+z*.13f),V3(-.30f+x*.143f,.051f,-.14f+z*.13f),blue);}
    else if(id==5){mb_box(&m,V3(-.21f,0,-.025f),V3(.21f,.30f,.025f),wood);mb_box(&m,V3(-.18f,.025f,.026f),V3(.18f,.275f,.029f),cream);mb_box(&m,V3(-.15f,.06f,.029f),V3(.15f,.23f,.033f),blue);}
    else if(id==6){mb_cyl(&m,V3(0,0,0),V3(0,.19f,0),.095f,.14f,16,wood,dark,true);for(int i=0;i<9;i++){float a=i*PI*2/9;mb_ellipsoid(&m,V3(cosf(a)*.10f,.30f+(i%3)*.035f,sinf(a)*.10f),V3(.075f,.14f,.055f),10,6,leaf);}}
    else if(id==7){for(int s=-1;s<=1;s+=2)mb_box(&m,V3(s*.38f-.025f,0,-.60f),V3(s*.38f+.025f,.16f,.60f),metal);for(int j=0;j<6;j++)mb_box(&m,V3(-.40f,.02f,-.55f+j*.22f),V3(.40f,.06f,-.52f+j*.22f),metal);}
    else if(id==8){for(int s=-1;s<=1;s+=2)mb_box(&m,V3(s*.18f-.023f,0,-.035f),V3(s*.18f+.023f,1.55f,.035f),metal);for(int j=0;j<6;j++)mb_box(&m,V3(-.18f,.15f+j*.24f,-.028f),V3(.18f,.19f+j*.24f,.028f),metal);}
    else if(id==9||id==10){mb_box(&m,V3(-.14f,0,-.09f),V3(.14f,.15f,.09f),dark);for(int j=0;j<(id==9?2:1);j++){float x=id==9?(j?-.08f:.08f):0;mb_cyl(&m,V3(x,.08f,.09f),V3(x,.08f,.12f),.05f,.05f,16,metal,dark,true);}mb_box(&m,V3(-.04f,.11f,.092f),V3(.04f,.136f,.096f),cream);}
    else{mb_box(&m,V3(-.25f,0,-.19f),V3(.25f,.24f,.19f),wood);for(int j=0;j<4;j++)mb_box(&m,V3(-.252f,.01f+j*.057f,.191f),V3(.252f,.017f+j*.057f,.197f),dark);mb_box(&m,V3(-.035f,.14f,.20f),V3(.035f,.20f,.215f),metal);}
    return mb_upload(&m);
}
static Mesh furniture_model(int id){
    MB m={0};RGBA wood=rgba(0x9c7853,0),dark=rgba(0x443c35,0),cream=rgba(0xe2d9c4,0),steel=rgba(0x8d9292,0),blue=rgba(0x466b78,0),black=rgba(0x272b2a,0);
    if(id==0||id==1||id==8||id==13){
        float w=id==1?.42f:id==8?.34f:.22f,d=id==1?.32f:.20f,y=id==1?.69f:id==8?.54f:.40f;
        for(int x=-1;x<=1;x+=2)for(int z=-1;z<=1;z+=2)mb_box(&m,V3(x*w*.85f-.026f,0,z*d*.85f-.026f),V3(x*w*.85f+.026f,y,z*d*.85f+.026f),dark);
        mb_bevel(&m,V3(-w,y,-d),V3(w,y+.06f,d),.015f,wood);
        for(int x=-1;x<=1;x+=2)mb_bevel(&m,V3(x*w*.75f-.018f,.14f,-d*.85f),V3(x*w*.75f+.018f,.18f,d*.85f),.008f,dark);
        if(id==0){for(int x=-1;x<=1;x+=2)mb_bevel(&m,V3(x*w*.84f-.025f,y+.06f,-d),V3(x*w*.84f+.025f,.84f,-d+.045f),.009f,wood);mb_bevel(&m,V3(-w,.70f,-d),V3(w,.84f,-d+.045f),.012f,wood);mb_bevel(&m,V3(-w+.018f,y+.06f,-d+.018f),V3(w-.018f,y+.105f,d-.018f),.018f,cream);}
        if(id==8||id==13){mb_box(&m,V3(-w,.12f,-d),V3(w,.17f,d),wood);mb_box(&m,V3(-w,y+.25f,-d),V3(w,y+.30f,d),wood);}
    }else if(id==2||id==3){
        float w=id==2?.60f:.37f,d=id==2?.31f:.80f;
        mb_bevel(&m,V3(-w,.02f,-d),V3(w,.25f,d),.028f,wood);
        int cushions=id==2?2:1;for(int k=0;k<cushions;k++){float l=-w+2*w*k/cushions+.012f,r=-w+2*w*(k+1)/cushions-.012f;mb_bevel(&m,V3(l,.25f,-d+.012f),V3(r,.43f,d-.012f),.05f,blue);}
        for(int x=-1;x<=1;x+=2)for(int z=-1;z<=1;z+=2)mb_cyl(&m,V3(x*w*.78f,0,z*d*.76f),V3(x*w*.78f,.07f,z*d*.76f),.035f,.045f,12,dark,dark,true);
        mb_bevel(&m,V3(-w,.40f,-d),V3(w,id==2?.77f:.52f,-d+.18f),.042f,cream);
        if(id==2)for(int x=-1;x<=1;x+=2)mb_bevel(&m,V3(x*w-.07f,.25f,-d),V3(x*w+.07f,.56f,d),.034f,blue);
    }else if(id==5){ // accessible refrigerator shelves, opening toward +Z
        mb_bevel(&m,V3(-.31f,0,-.28f),V3(.31f,.08f,.28f),.018f,cream);
        mb_bevel(&m,V3(-.31f,.08f,-.28f),V3(-.265f,1.04f,.28f),.012f,cream);
        mb_bevel(&m,V3(.265f,.08f,-.28f),V3(.31f,1.04f,.28f),.012f,cream);
        mb_box(&m,V3(-.265f,.08f,-.28f),V3(.265f,1.04f,-.235f),steel);
        mb_bevel(&m,V3(-.31f,1.00f,-.28f),V3(.31f,1.04f,.28f),.012f,cream);
        for(int j=0;j<2;j++){float y=.39f+j*.31f;mb_bevel(&m,V3(-.265f,y-.026f,-.235f),V3(.265f,y,.28f),.006f,cream);mb_cyl(&m,V3(-.26f,y-.013f,.28f),V3(.26f,y-.013f,.28f),.009f,.009f,10,steel,steel,true);}
        mb_bevel(&m,V3(-.25f,.955f,-.233f),V3(.25f,.985f,-.19f),.006f,cream);
    }else if(id>=4&&id<=7){
        float w=id==7?.48f:.31f,d=.28f,h=id==5?1.04f:.76f;
        mb_bevel(&m,V3(-w,0,-d),V3(w,h,d),.025f,id==5?cream:wood);
        for(int j=0;j<2;j++){float y=.045f+j*(h-.09f)*.5f;mb_bevel(&m,V3(-w+.035f,y,d-.008f),V3(w-.035f,y+(h-.09f)*.5f-.018f,d+.018f),.012f,id==5?cream:wood);mb_cyl(&m,V3(-.07f,y+.09f,d+.033f),V3(.07f,y+.09f,d+.033f),.014f,.014f,12,steel,steel,true);}
        mb_bevel(&m,V3(-w-.02f,h,-d-.02f),V3(w+.02f,h+.04f,d+.02f),.014f,id==6?black:cream);
        mb_box(&m,V3(-w+.04f,h*.45f,d),V3(w-.04f,h*.45f+.035f,d+.05f),steel);
        if(id==6)for(int x=-1;x<=1;x+=2)mb_cyl(&m,V3(x*.15f,h+.04f,0),V3(x*.15f,h+.06f,0),.10f,.10f,12,steel,black,true);
    }else if(id==9){
        mb_box(&m,V3(-.17f,0,-.24f),V3(.17f,.35f,.15f),cream);
        mb_ellipsoid(&m,V3(0,.36f,.05f),V3(.22f,.10f,.29f),12,6,cream);
        mb_box(&m,V3(-.21f,.32f,-.30f),V3(.21f,.69f,-.12f),cream);
    }else if(id==10){
        mb_box(&m,V3(-.14f,0,-.12f),V3(.14f,.27f,.12f),black);mb_box(&m,V3(-.12f,.18f,.12f),V3(.12f,.29f,.20f),steel);
    }else if(id==11){
        mb_cyl(&m,V3(0,0,0),V3(0,.22f,0),.13f,.18f,12,wood,wood,true);mb_cyl(&m,V3(0,.22f,0),V3(0,.23f,0),.16f,.16f,12,dark,dark,true);
    }else{
        mb_cyl(&m,V3(0,0,0),V3(0,.035f,0),.16f,.16f,12,dark,dark,true);
        mb_cyl(&m,V3(0,.035f,0),V3(0,.55f,0),.025f,.025f,8,steel,steel,true);
        mb_cyl(&m,V3(0,.48f,0),V3(0,.68f,0),.21f,.11f,12,cream,cream,true);
    }
    return mb_upload(&m);
}
static void sandbox_meshes(void)
{
    MB m={0};
    mb_box(&m,V3(-.5f,-.5f,-.5f),V3(.5f,.5f,.5f),rgba(0xffffff,0));
    estate_cube=mb_upload(&m);
    for(int i=0;i<14;i++)furniture_mesh[i]=furniture_model(i);
    for(int i=0;i<12;i++)nomad_mesh[i]=nomad_object(i);
    for(int i=0;i<8;i++)decor_mesh[i]=decor_model(i);
    for(int i=0;i<garment_count;i++){
        Garment *g=&garments[i];
        m=(MB){.skin=true}; garment_geometry(&m,g); g->worn=mb_upload(&m);
        m=(MB){0}; garment_geometry(&m,g);
        float bottom=1e9f;
        for(int j=0;j<m.nv;j++) bottom=fminf(bottom,m.v[3*j+1]);
        float scale=g->group==GARMENT_HAT?.84f:.42f;
        for(int j=0;j<m.nv;j++){
            m.v[3*j]*=scale; m.v[3*j+1]=(m.v[3*j+1]-bottom)*scale; m.v[3*j+2]*=scale;
        }
        g->placed=mb_upload(&m);
    }
    for(int i=0;i<4;i++)garden_tool_mesh[i]=garden_tool(i);
    for(int i=0;i<crop_count;i++)crops[i].mesh=crop_mesh(i);
    for(int i=0;i<repair_part_count;i++)repair_parts[i].mesh=repair_mesh(repair_parts[i].shape);
}

Mesh fp_hand_mesh;
void assets_load(void)
{
    MB hand={0};
    RGBA skin=rgba(0xb98361,0), sleeve=rgba(0x494d46,0);
    mb_ellipsoid(&hand,V3(0,0,-.047f),V3(.042f,.027f,.087f),20,12,skin);
    for(int j=0;j<4;j++){float x=-.032f+j*.021f,l=.074f+(j==1?.018f:j==2?.012f:0);mb_cyl(&hand,V3(x,0,.012f),V3(x,-.006f,l-.015f),.010f,.008f,12,skin,skin,true);mb_ellipsoid(&hand,V3(x,-.006f,l-.015f),V3(.0085f,.009f,.018f),12,8,skin);mb_ellipsoid(&hand,V3(x,.002f,l-.009f),V3(.0055f,.0018f,.009f),10,6,rgba(0xd3aa90,0));}
    mb_ellipsoid(&hand,V3(-.040f,-.008f,-.012f),V3(.014f,.017f,.038f),14,8,skin);
    mb_cyl(&hand,V3(0,0,-.35f),V3(0,0,-.10f),.051f,.037f,20,sleeve,sleeve,true);
    mb_cyl(&hand,V3(0,0,-.119f),V3(0,0,-.093f),.039f,.036f,20,rgba(0x373b35,0),sleeve,true);
    fp_hand_mesh=mb_upload(&hand);
    build_skeleton();
    sandbox_meshes();
    build_cars();
    body_mesh[BODY_MALE] = body(false);
    body_mesh[BODY_FEMALE] = body(true);
    for (int i = 0; i < HAIR_COUNT; i++) hair_mesh[i] = hair(i);
    for (int i = W_PISTOL; i < W_COUNT; i++) gun_mesh[i] = gun(i);
    for (int i = 0; i < PROP_COUNT; i++) prop_mesh[i] = prop(i);
    for (int i = 0; i < ICON_COUNT; i++) item_mesh[i] = item_model(i);
    for(int i=0;i<8;i++)survival_supply_mesh[i]=supply_model(i);
    build_clips();
}

// ---------------------------------------------------------------- sampling (as upstream)

void pose_sample(const Clip *c, float t, Quaternion *rot, Vector3 *hips)
{
    int nb = skel.count, last = c->frames - 1;
    float ft = t * c->fps, span = (float)last;
    ft = c->loop ? fmodf(fmodf(ft, span) + span, span) : Clamp(ft, 0, span);
    int f0 = (int)ft, f1 = f0 < last ? f0 + 1 : (c->loop ? 0 : f0);
    float k = ft - f0;
    const Quaternion *a = c->rot + f0 * nb, *b = c->rot + f1 * nb;
    for (int i = 0; i < nb; i++) {
        Quaternion q = b[i];
        if (a[i].x * q.x + a[i].y * q.y + a[i].z * q.z + a[i].w * q.w < 0) q = (Quaternion){ -q.x, -q.y, -q.z, -q.w };
        rot[i] = QuaternionNormalize(QuaternionLerp(a[i], q, k));
    }
    *hips = Vector3Lerp(c->hips[f0], c->hips[f1], k);
}

// raylib multiplies left-to-right: MatrixMultiply(a, b) applies a first, then b
void pose_matrices(const Quaternion *rot, Vector3 hips, Matrix *out)
{
    Matrix world[MAX_BONES];
    for (int i = 0; i < skel.count; i++) {
        Vector3 p = i == skel.hips ? hips : skel.bind_pos[i];
        Matrix local = MatrixMultiply(QuaternionToMatrix(rot[i]), MatrixTranslate(p.x, p.y, p.z));
        world[i] = skel.parent[i] < 0 ? local : MatrixMultiply(local, world[skel.parent[i]]);
        out[i] = MatrixMultiply(skel.inv_bind[i], world[i]);
    }
}
