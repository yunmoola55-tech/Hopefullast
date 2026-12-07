// =================================================================================================
//  CHILL VOID  -  first-person hangout sandbox.  raylib 5.x  /  C++17
//
//  You are Peter, in a neon bedroom with a bag of stuff.
//    1 CART      pen carts (screw onto your battery), gold Ace pods, Fuego dual-chamber disposables.
//                every cart has a STRAIN (Indica / Sativa / Hybrid, each feels different) and a hidden QUALITY.
//                M = inspect: THICK slow oil = good + lasts, THIN fast oil = boof.  press 1 again = next cart.
//    2 WHISKEY   real liquid, runs out
//    3 SLUSHIE   nic vape with a light + live puff counter (M to read the screen)
//    4 JOINT     roll it at the table first. smoother, nicer high than a cart.
//    5 LIGHTER   runs out slowly
//    Hold LMB to inhale, release to exhale. Hold a cart too long = BLINKER (and you cough).
//    T cycles tricks (rings / ghost / dragon).  Smoke LINGERS: hotbox the room and you get a contact high + cough.
//
//  WASD move | Shift sprint | Mouse look | 1-5 equip | Q holster | LMB use | M inspect | F screw cart on
//  C switch chamber | T trick | E interact (table = roll, dresser = stash) | R sober up | F1 help | ESC pause
// =================================================================================================
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

// =================================================================================================
//  SHADERS  (GLSL 330)
// =================================================================================================
static const char* kLitVS = R"GLSL(#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
out vec3 fragPosition;
out vec2 fragTexCoord;
out vec4 fragColor;
out vec3 fragNormal;
void main()
{
    fragPosition = vec3(matModel*vec4(vertexPosition, 1.0));
    fragTexCoord = vertexTexCoord;
    fragColor    = vertexColor;
    fragNormal   = normalize(vec3(matNormal*vec4(vertexNormal, 1.0)));
    gl_Position  = mvp*vec4(vertexPosition, 1.0);
}
)GLSL";

// directional + hemisphere ambient + 4 coloured point lights (the neon) + emissive texture + optional glow
static const char* kLitFS = R"GLSL(#version 330
in vec3 fragPosition;
in vec2 fragTexCoord;
in vec4 fragColor;
in vec3 fragNormal;
uniform sampler2D texture0;
uniform sampler2D texEmission;
uniform vec4  colDiffuse;
uniform vec3  viewPos;
uniform vec3  lightDir;
uniform vec3  sunCol;
uniform vec3  ambLow;
uniform vec3  ambHigh;
uniform vec3  plPos[4];
uniform vec3  plCol[4];
uniform float alphaCut;
uniform float emitOn;
uniform float emitFlipV;
uniform float emitStrength;
uniform vec3  glow;
out vec4 finalColor;
void main()
{
    vec4 tex = texture(texture0, fragTexCoord)*colDiffuse*fragColor;
    if (alphaCut > 0.5) { if (tex.a < 0.5) discard; tex.a = 1.0; }

    vec3 n = normalize(fragNormal);
    if (!gl_FrontFacing) n = -n;
    vec3 V = normalize(viewPos - fragPosition);
    vec3 L = normalize(-lightDir);
    vec3 H = normalize(L + V);

    vec3 diff = mix(ambLow, ambHigh, n.y*0.5 + 0.5) + sunCol*max(dot(n, L), 0.0);
    vec3 spec = vec3(pow(max(dot(n, H), 0.0), 40.0)*0.20);
    for (int i = 0; i < 4; i++)
    {
        vec3  d    = plPos[i] - fragPosition;
        float dist = length(d);
        vec3  Ld   = d/max(dist, 1e-4);
        float att  = 1.0/(1.0 + dist*dist*0.9);
        diff += plCol[i]*max(dot(n, Ld), 0.0)*att;
        spec += plCol[i]*pow(max(dot(n, normalize(Ld + V)), 0.0), 32.0)*0.15*att;
    }
    float rim = pow(1.0 - max(dot(n, V), 0.0), 3.0)*0.10;
    vec3 lit = tex.rgb*diff + spec + vec3(0.45, 0.6, 1.0)*rim;
    if (emitOn > 0.5)
    {
        vec2 euv = vec2(fragTexCoord.x, mix(fragTexCoord.y, 1.0 - fragTexCoord.y, emitFlipV));
        lit += texture(texEmission, euv).rgb*emitStrength;
    }
    lit += glow;
    finalColor = vec4(lit, tex.a);
}
)GLSL";

// LIQUID.  The surface is a plane that stays level with the world (gravity) but LAGS behind the container as it
// tilts - slowly for thick oil, quickly for thin.  Everything above the plane is discarded, so the oil is a real
// volume with a tilted surface, not a block sliding around.
static const char* kOilFS = R"GLSL(#version 330
in vec3 fragPosition;
in vec2 fragTexCoord;
in vec4 fragColor;
in vec3 fragNormal;
uniform vec3  viewPos;
uniform vec3  lightDir;
uniform vec3  oilN;
uniform vec3  oilP;
uniform float oilD;
uniform float oilRipple;
uniform vec4  oilCol;
uniform float visc;
uniform float time;
out vec4 finalColor;
void main()
{
    float side = dot(fragPosition - oilP, oilN);
    float rip  = oilRipple*sin(dot(fragPosition, vec3(380.0, 110.0, 290.0)) + time*(7.0 - 5.0*visc))*0.0008;
    if (side > oilD + rip) discard;

    vec3 n = normalize(fragNormal);
    if (!gl_FrontFacing) n = -n;
    vec3 V = normalize(viewPos - fragPosition);
    float fres = pow(1.0 - max(dot(n, V), 0.0), 2.0);
    float ndl  = max(dot(n, normalize(-lightDir)), 0.0);
    vec3 col = oilCol.rgb*(0.60 + 0.40*ndl)*mix(1.0, 0.80, visc) + fres*vec3(1.0, 0.92, 0.55)*0.30;
    float edge = 1.0 - smoothstep(0.0, 0.0012, (oilD + rip) - side);       // bright meniscus line right at the surface
    col += edge*vec3(1.0, 0.95, 0.70)*0.40;
    finalColor = vec4(col, oilCol.a*(gl_FrontFacing ? 1.0 : 0.80));
}
)GLSL";

// ---- pass A: feedback.  mixes in the previous frame => motion trails ---------------------------
static const char* kTrailFS = R"GLSL(#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;   // this frame's scene
uniform sampler2D texture1;   // last frame's accumulated image
uniform float trail;          // 0 = off, ~0.6 = long smeary trails
uniform float zoom;           // tiny outward drift of the echo
out vec4 finalColor;
void main()
{
    vec3 cur  = texture(texture0, fragTexCoord).rgb;
    vec2 puv  = 0.5 + (fragTexCoord - 0.5)*(1.0 - zoom);
    vec3 prev = texture(texture1, puv).rgb;
    finalColor = vec4(mix(cur, prev, trail), 1.0);
}
)GLSL";

// ---- pass B: the "feels" ------------------------------------------------------------------------
//   weed  : shaped by the STRAIN (sleepy / energetic / warpy / tint / red-eyes) and by joint-vs-cart smoothness
//   booze : sideways sway, double vision, amber wash, heavy eyelids
//   nic   : crisp contrast, cool tint, tremor + glare + tunnel vision head-rush
//   cough : blur + shake + dark edges for a moment
static const char* kPostFS = R"GLSL(#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec4  colDiffuse;
uniform float time;
uniform float weed;
uniform float booze;
uniform float nic;
uniform float rush;
uniform float haze;
uniform float ledFlash;
uniform float cough;
uniform float wSleepy;
uniform float wEnergy;
uniform float wWarp;
uniform float wSat;
uniform float wRed;
uniform float wSoft;
uniform vec3  wTint;
out vec4 finalColor;

vec3 saturateColor(vec3 c, float s)
{
    float l = dot(c, vec3(0.299, 0.587, 0.114));
    return mix(vec3(l), c, s);
}

void main()
{
    vec2  uv = fragTexCoord;
    vec2  c  = uv - 0.5;
    float r  = length(c);

    // ---------- warp ----------
    vec2 d = uv;
    d = 0.5 + (d - 0.5)*(1.0 - weed*0.030*wWarp*sin(time*0.7));
    d += weed*0.009*wWarp*vec2(sin(uv.y*9.0 + time*0.8), cos(uv.x*8.0 + time*0.6));
    d += weed*wEnergy*0.0016*vec2(sin(time*47.0 + uv.y*50.0), cos(time*41.0 + uv.x*50.0));
    d.x += booze*0.020*sin(uv.y*5.0 + time*1.4)*(1.3 - uv.y);
    d.y += booze*0.007*sin(uv.x*4.0 + time*1.1);
    d += rush*0.0030*vec2(sin(time*95.0 + uv.y*60.0), cos(time*87.0 + uv.x*60.0));
    d.y += cough*0.022*sin(time*62.0);

    // ---------- sample: chromatic aberration + soft blur ----------
    float blur = weed*0.0030*(0.7 + 0.6*wSoft) + booze*0.0045 + cough*0.010;
    float ca   = weed*0.0020*wWarp + booze*0.0020 + rush*0.0060 + cough*0.004;
    vec3 col;
    col.r = texture(texture0, d + c*ca).r;
    col.g = texture(texture0, d).g;
    col.b = texture(texture0, d - c*ca).b;
    if (blur > 0.0004)
    {
        vec3 acc = col;
        acc += texture(texture0, d + vec2( blur, 0.0)).rgb;
        acc += texture(texture0, d + vec2(-blur, 0.0)).rgb;
        acc += texture(texture0, d + vec2(0.0,  blur)).rgb;
        acc += texture(texture0, d + vec2(0.0, -blur)).rgb;
        acc += texture(texture0, d + vec2( blur,  blur)*0.7).rgb;
        acc += texture(texture0, d + vec2(-blur,  blur)*0.7).rgb;
        acc += texture(texture0, d + vec2( blur, -blur)*0.7).rgb;
        acc += texture(texture0, d + vec2(-blur, -blur)*0.7).rgb;
        col = acc/9.0;
    }
    col += max(col - 0.55, 0.0)*weed*(0.35 + 0.60*wSoft);                  // glow (a joint glows more)

    // ---------- booze: double vision ----------
    vec2 off = vec2(0.010 + 0.008*sin(time*0.7), 0.003*sin(time*1.3))*booze*(0.6 + r*2.0);
    col = mix(col, texture(texture0, d + off).rgb, 0.5*booze);

    // ---------- colour grading ----------
    col = saturateColor(col, 1.0 + weed*0.55*wSat + nic*0.10 - booze*0.15);
    col *= mix(vec3(1.0), wTint, weed);                                                      // strain tint
    col += weed*wSoft*0.035*vec3(1.0, 0.78, 0.55);                                           // joint: warm soft lift
    col  = mix(col, col*vec3(1.14, 0.95, 0.76) + vec3(0.025, 0.012, 0.0), booze*0.85);
    col  = mix(col, (col - 0.5)*1.18 + 0.5, nic*0.6);
    col *= mix(vec3(1.0), vec3(0.95, 1.00, 1.07), nic*0.7);
    col += rush*rush*0.22*vec3(0.9, 0.95, 1.0)*(1.0 - smoothstep(0.0, 0.9, r));

    // ---------- vignettes / lids ----------
    float vig = smoothstep(0.30, 0.95, r);
    col = mix(col, col*vec3(0.55, 0.28, 0.28), vig*weed*0.6*wRed);                           // red-eye edges
    float breath = 0.5 + 0.5*sin(time*0.9);
    col *= 1.0 - vig*booze*(0.45 + 0.25*breath);
    float lid = booze*(0.10 + 0.05*sin(time*0.55) + 0.03*sin(time*1.7))
              + weed*wSleepy*(0.08 + 0.04*sin(time*0.35) + 0.02*sin(time*1.1));              // sleepy strains droop
    col *= 1.0 - smoothstep(0.5 - lid - 0.10, 0.5 - lid, abs(c.y));
    float beat = pow(max(sin(time*9.0), 0.0), 6.0);
    float tun  = rush*0.55 + nic*0.16*beat;
    col *= 1.0 - tun*smoothstep(0.22, 0.85, r);
    col *= 1.0 - cough*0.35*smoothstep(0.2, 0.9, r) - cough*0.12;                            // cough: blur, shake, dark edges
    col *= 1.0 + weed*wEnergy*0.06*(0.5 + 0.5*sin(time*8.0));                                // energetic strains pulse

    // hotbox haze: lifts the blacks, flattens contrast, adds a grey-blue veil
    float lum = dot(col, vec3(0.299, 0.587, 0.114));
    col = mix(col, vec3(lum*0.55 + 0.34)*vec3(0.88, 0.90, 0.95), haze*0.60);
    // LED flash from the bottom of the screen
    col += ledFlash*vec3(1.0, 0.58, 0.18)*exp(-uv.y*6.0)*exp(-abs(c.x)*3.2)*0.95;

    finalColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
)GLSL";

// =================================================================================================
//  DATA
// =================================================================================================
enum Slot { SLOT_CART = 0, SLOT_WHISKEY, SLOT_NIC, SLOT_JOINT, SLOT_LIGHTER, SLOT_COUNT };
enum Sub  { SUB_WEED = 0, SUB_BOOZE, SUB_NIC, SUB_COUNT };
enum Design { D_PEN = 0, D_ACE, D_FUEGO };

// One "feel".  `target` jumps up when you use something and drains on its own;
// `level` chases `target` with time-constant `tau` => that is the onset speed.
struct Substance { float target, level, tau, decay; };

struct Prop {
    Model   model{};
    bool    ok     = false;
    Vector3 center{0, 0, 0};
    Vector3 size{1, 1, 1};
    float   minY   = 0.0f;
    float   maxDim = 1.0f;
};

struct Item {
    const char* name = "";
    const char* file = "";
    const char* feel = "";
    Color  accent{255, 255, 255, 255};
    float  heldLen = 0.15f;       // longest side while in your hand (metres)
    int    sub = -1;              // which feel it feeds (-1 = none)
    float  raiseTime = 0.4f;      // seconds to bring it to your lips
    float  maxHold = 2.0f;        // longest single inhale / sip
    float  dose = 0.3f;           // how much of the feel one go adds
    float  exhale = 0.0f;         // seconds of exhale cloud   (small! one hit is not a smoke machine)
    float  puffSize = 0.0f;       // 0 = no cloud
    float  rate = 40.0f;          // smoke puffs / second while exhaling
    float  hazeAdd = 0.0006f;     // how much each puff adds to the room's lingering haze
    float  life0 = 4.0f, life1 = 8.0f;   // how long a puff lives
    Color  puffTint{255, 255, 255, 255};
    bool   procedural = false;    // built in code (carts, lighter)
    Prop   prop;
};

// ---- weed "styles": every strain feels different --------------------------------------------------
struct Style {
    float sleepy, energy, warp, trail, sat, red, soft, speed;    // look + movement
    float tr, tg, tb;                                              // tint
    float onset, decayDiv, harsh;                                  // onset seconds, drain = 1/decayDiv per s, cough tendency
};
struct Strain { const char* name; const char* type; Style st; };

static const Strain kStrains[] = {
    { "Green Zushii",  "Indica", { 0.75f, 0.05f, 0.55f, 0.85f, 0.95f, 0.60f, 0.20f, 0.70f, 0.82f, 1.06f, 0.86f, 5.0f, 130.0f, 0.10f } },
    { "Sour Diesel",   "Sativa", { 0.00f, 0.85f, 0.70f, 0.50f, 1.15f, 0.45f, 0.10f, 1.20f, 1.08f, 1.10f, 0.82f, 3.0f,  90.0f, 0.30f } },
    { "Lemon Haze",    "Sativa", { 0.00f, 0.95f, 0.35f, 0.40f, 1.25f, 0.35f, 0.10f, 1.28f, 1.12f, 1.10f, 0.78f, 3.2f,  95.0f, 0.15f } },
    { "Purple Punch",  "Indica", { 0.90f, 0.00f, 0.40f, 1.00f, 1.00f, 0.55f, 0.20f, 0.60f, 1.02f, 0.82f, 1.10f, 5.5f, 140.0f, 0.08f } },
    { "Blue Dream",    "Hybrid", { 0.35f, 0.40f, 0.50f, 0.70f, 1.05f, 0.40f, 0.20f, 0.95f, 0.84f, 0.96f, 1.12f, 4.0f, 110.0f, 0.10f } },
    { "Gelato 41",     "Hybrid", { 0.40f, 0.45f, 0.45f, 0.60f, 1.15f, 0.45f, 0.20f, 0.95f, 1.10f, 0.88f, 1.02f, 4.0f, 110.0f, 0.08f } },
    { "Gorilla Glue",  "Hybrid", { 0.55f, 0.30f, 0.65f, 0.80f, 1.00f, 0.65f, 0.20f, 0.85f, 0.95f, 1.00f, 0.80f, 4.5f, 115.0f, 0.40f } },
};
static const int kStrainCount = (int)(sizeof(kStrains) / sizeof(kStrains[0]));

static Style MixStyle(const Style& a, const Style& b, float t)
{
    Style r{};
    const float* pa = &a.sleepy; const float* pb = &b.sleepy; float* pr = &r.sleepy;
    for (int i = 0; i < (int)(sizeof(Style) / sizeof(float)); i++) pr[i] = Lerp(pa[i], pb[i], t);
    return r;
}

// a rolled joint feels nicer than a cart: softer, warmer, less warpy, longer, gentler
static Style JointStyle(const Style& s, float q)
{
    Style r = s;
    r.warp *= 0.55f; r.trail *= 0.70f; r.red *= 0.30f; r.soft = 0.95f; r.sat *= 0.95f;
    r.onset *= 1.15f; r.decayDiv *= 1.25f; r.harsh *= 0.5f * Lerp(1.3f, 0.7f, q);
    return r;
}

// ---- products -------------------------------------------------------------------------------------
struct Cart {
    int   design;       // D_PEN / D_ACE / D_FUEGO
    int   sA, sB;       // strain (sB >= 0 = dual chamber)
    float q;            // hidden quality 0 (boof) .. 1 (fire): thick slow oil, lasts, hits strong
    float oil[2];       // tank / chamber fill
    bool  attached;     // 510 pens must be screwed onto the battery; disposables are always "attached"
    bool  tasted;
    int   chamber;      // which chamber you're pulling from
};
struct Joint { float life; bool lit; int strain; float q; };

struct OilSim { Vector3 nLocal{0.0f, 1.0f, 0.0f}; float ripple = 0.0f; };

// a blob of smoke living in the WORLD (billboard), so it hangs in the air when you turn away
struct Puff {
    Vector3 pos, vel;
    float   age, life, size0, size1, rot, rotVel, seed, strength, drag, aux;
    int     tex;                  // 0..2 smoke, 3 = ring
    int     tag;                  // 0 normal, 1 ambient (hotbox), 2 ghost
    Color   tint;
};

struct Glow { Vector3 pos; float size; Color col; };    // additive light sprite (LED, ember, flame)
struct Notif { std::string text; float t; };

// shader handles the helpers need
static Shader g_lit;
static int g_locEmitOn = -1, g_locAlphaCut = -1, g_locGlow = -1, g_locFlipV = -1;

struct OilGfx {
    Shader sh{};
    int locN = -1, locP = -1, locD = -1, locRip = -1, locCol = -1, locVisc = -1, locTime = -1, locView = -1, locLight = -1;
    Material mat{};
    Vector3 view{0, 0, 0};
    float time = 0.0f;
};

struct OilPlane { Vector3 n, p; float d, ripple, visc; };

// =================================================================================================
//  HELPERS
// =================================================================================================
static float Smooth01(float x) { x = Clamp(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }
static float Rand01()          { return (float)GetRandomValue(0, 10000) / 10000.0f; }
static float RandRange(float a, float b) { return a + (b - a) * Rand01(); }

static float WrapPi(float a)
{
    a = fmodf(a + PI, 2.0f * PI);
    if (a < 0) a += 2.0f * PI;
    return a - PI;
}

static std::string FindAsset(const char* name)
{
    const std::string app = GetApplicationDirectory();
    const std::string tries[] = {
        std::string("assets/") + name, std::string("../assets/") + name,
        app + "assets/" + name, app + "../assets/" + name, app + "../../assets/" + name,
    };
    for (const std::string& t : tries)
        if (FileExists(t.c_str())) return t;
    return std::string("assets/") + name;
}

static Prop LoadProp(const char* file, Shader lit)
{
    Prop p;
    const std::string path = FindAsset(file);
    p.model = LoadModel(path.c_str());
    if (p.model.meshCount > 0) {
        p.ok = true;
    } else {
        TraceLog(LOG_WARNING, "CHILLVOID: could not load '%s' - using a placeholder box", path.c_str());
        p.model = LoadModelFromMesh(GenMeshCube(1.0f, 1.0f, 1.0f));
    }
    for (int i = 0; i < p.model.materialCount; i++) p.model.materials[i].shader = lit;

    const BoundingBox bb = GetModelBoundingBox(p.model);
    p.center = Vector3{ (bb.min.x + bb.max.x) * 0.5f, (bb.min.y + bb.max.y) * 0.5f, (bb.min.z + bb.max.z) * 0.5f };
    p.size   = Vector3Subtract(bb.max, bb.min);
    p.minY   = bb.min.y;
    p.maxDim = fmaxf(p.size.x, fmaxf(p.size.y, p.size.z));
    if (p.maxDim <= 0.0f) p.maxDim = 1.0f;
    return p;
}

static void SetGlow(Vector3 g) { SetShaderValue(g_lit, g_locGlow, &g, SHADER_UNIFORM_VEC3); }

// Draw every mesh of a prop. Opaque first, then see-through (glass, windows) with depth-writes off.
// Meshes with an emissive texture (the neon!) switch the emission on in the shader.
static void DrawProp(const Prop& p, Matrix xf, bool cutout = false)
{
    const float one = 1.0f, zero = 0.0f;
    if (cutout) SetShaderValue(g_lit, g_locAlphaCut, &one, SHADER_UNIFORM_FLOAT);
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) rlDisableDepthMask();
        for (int i = 0; i < p.model.meshCount; i++) {
            const Material& mat = p.model.materials[p.model.meshMaterial[i]];
            const bool translucent = mat.maps[MATERIAL_MAP_ALBEDO].color.a != 255;
            if (translucent != (pass == 1)) continue;
            const float on = (mat.maps[MATERIAL_MAP_EMISSION].texture.id > 0) ? 1.0f : 0.0f;
            SetShaderValue(g_lit, g_locEmitOn, &on, SHADER_UNIFORM_FLOAT);
            DrawMesh(p.model.meshes[i], mat, xf);
        }
        if (pass == 1) rlEnableDepthMask();
    }
    SetShaderValue(g_lit, g_locEmitOn, &zero, SHADER_UNIFORM_FLOAT);
    if (cutout) SetShaderValue(g_lit, g_locAlphaCut, &zero, SHADER_UNIFORM_FLOAT);
}

// centre it, scale it to `len` metres on its longest side
static Matrix PlaceMatrix(const Prop& p, float len)
{
    const float s = len / p.maxDim;
    return MatrixMultiply(MatrixTranslate(-p.center.x, -p.center.y, -p.center.z), MatrixScale(s, s, s));
}

static Matrix CamToWorld(const Camera3D& cam) { return MatrixInvert(MatrixLookAt(cam.position, cam.target, cam.up)); }

// rotation taking local +Y onto `a`
static Matrix RotToAxis(Vector3 a)
{
    a = Vector3Normalize(a);
    const Vector3 y{0.0f, 1.0f, 0.0f};
    const Vector3 k = Vector3CrossProduct(y, a);
    const float s = Vector3Length(k), c = Vector3DotProduct(y, a);
    if (s < 1e-5f) return (c > 0.0f) ? MatrixIdentity() : MatrixRotateX(PI);
    return MatrixRotate(Vector3Scale(k, 1.0f / s), atan2f(s, c));
}

// roll about the item's long axis so its FRONT (+Z in model space: label, screen, window) faces you
static Matrix RollToFace(Vector3 axis, Matrix rot)
{
    axis = Vector3Normalize(axis);
    const Vector3 zl = Vector3Transform(Vector3{0.0f, 0.0f, 1.0f}, rot);              // where the model's front points now
    const Vector3 want{0.0f, 0.0f, 1.0f};                                              // camera space: toward the viewer
    Vector3 c = Vector3Subtract(zl, Vector3Scale(axis, Vector3DotProduct(zl, axis)));
    Vector3 t = Vector3Subtract(want, Vector3Scale(axis, Vector3DotProduct(want, axis)));
    if (Vector3Length(c) < 1e-4f || Vector3Length(t) < 1e-4f) return MatrixIdentity();
    c = Vector3Normalize(c); t = Vector3Normalize(t);
    const float ang = atan2f(Vector3DotProduct(axis, Vector3CrossProduct(c, t)), Vector3DotProduct(c, t));
    return MatrixRotate(axis, ang);
}

// item in CAMERA space (x right, y up, -z forward): centre `c`, long axis `axis`, optional extra tilt about the view axis
static Matrix HeldMatrix(Matrix base, Vector3 c, Vector3 axis, float tilt, const Camera3D& cam)
{
    const Matrix rot = RotToAxis(axis);
    Matrix m = MatrixMultiply(base, rot);
    m = MatrixMultiply(m, RollToFace(axis, rot));
    if (tilt != 0.0f) m = MatrixMultiply(m, MatrixRotateZ(tilt));
    m = MatrixMultiply(m, MatrixTranslate(c.x, c.y, c.z));
    return MatrixMultiply(m, CamToWorld(cam));
}

static float LookDot(Vector3 eye, Vector3 fwd, Vector3 point)
{
    return Vector3DotProduct(fwd, Vector3Normalize(Vector3Subtract(point, eye)));
}

// ---- procedural smoke sprites: domain-warped fractal noise, soft edges => wispy, billowy clouds ------
static float Hash21(int x, int y, unsigned seed)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xFFFFu) / 65535.0f;
}

static float ValueNoise(float x, float y, unsigned seed)
{
    const int xi = (int)floorf(x), yi = (int)floorf(y);
    const float xf = x - (float)xi, yf = y - (float)yi;
    const float u = xf * xf * (3.0f - 2.0f * xf), v = yf * yf * (3.0f - 2.0f * yf);
    return Lerp(Lerp(Hash21(xi, yi, seed), Hash21(xi + 1, yi, seed), u),
                Lerp(Hash21(xi, yi + 1, seed), Hash21(xi + 1, yi + 1, seed), u), v);
}

static float Fbm(float x, float y, unsigned seed)
{
    float sum = 0.0f, amp = 0.5f, freq = 1.0f;
    for (int i = 0; i < 5; i++) { sum += amp * ValueNoise(x * freq, y * freq, seed + (unsigned)i * 17u); freq *= 2.0f; amp *= 0.5f; }
    return sum;
}

static Texture2D MakeSmokeTexture(int n, unsigned seed)
{
    std::vector<Color> px((size_t)n * (size_t)n);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            const float fx = (float)x / (float)n * 3.5f, fy = (float)y / (float)n * 3.5f;
            const float qx = Fbm(fx, fy, seed), qy = Fbm(fx + 5.2f, fy + 1.3f, seed + 7u);      // domain warp = swirly
            const float dens = Clamp((Fbm(fx + 1.9f * qx, fy + 1.9f * qy, seed + 3u) - 0.30f) * 2.3f, 0.0f, 1.0f);
            const float nx = ((float)x + 0.5f) / (float)n * 2.0f - 1.0f, ny = ((float)y + 0.5f) / (float)n * 2.0f - 1.0f;
            float edge = Clamp((1.0f - sqrtf(nx * nx + ny * ny)) / 0.70f, 0.0f, 1.0f);          // fade to nothing at the rim
            edge = edge * edge * (3.0f - 2.0f * edge);
            px[(size_t)y * (size_t)n + (size_t)x] = Color{255, 255, 255, (unsigned char)(255.0f * dens * edge)};
        }
    Image img{ px.data(), n, n, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    Texture2D t = LoadTextureFromImage(img);                   // copies to the GPU; `px` frees itself
    SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    return t;
}

// smoke ring: a soft, slightly lumpy donut
static Texture2D MakeRingTexture(int n, unsigned seed)
{
    std::vector<Color> px((size_t)n * (size_t)n);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            const float nx = ((float)x + 0.5f) / (float)n * 2.0f - 1.0f, ny = ((float)y + 0.5f) / (float)n * 2.0f - 1.0f;
            const float r = sqrtf(nx * nx + ny * ny);
            const float ring = expf(-powf((r - 0.62f) / 0.13f, 2.0f));
            const float lump = Clamp(Fbm((float)x / (float)n * 5.0f, (float)y / (float)n * 5.0f, seed) * 1.6f - 0.15f, 0.25f, 1.0f);
            const float rim = 1.0f - Smooth01((r - 0.82f) / 0.18f);
            px[(size_t)y * (size_t)n + (size_t)x] = Color{255, 255, 255, (unsigned char)(255.0f * Clamp(ring * lump * rim, 0.0f, 1.0f))};
        }
    Image img{ px.data(), n, n, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    Texture2D t = LoadTextureFromImage(img);
    SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    return t;
}

// soft round light sprite for additive glows
static Texture2D MakeGlowTexture(int n)
{
    std::vector<Color> px((size_t)n * (size_t)n);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            const float nx = ((float)x + 0.5f) / (float)n * 2.0f - 1.0f, ny = ((float)y + 0.5f) / (float)n * 2.0f - 1.0f;
            const float r2 = nx * nx + ny * ny;
            px[(size_t)y * (size_t)n + (size_t)x] = Color{255, 255, 255, (unsigned char)(255.0f * Clamp(expf(-r2 * 4.5f) * (1.0f - Smooth01(r2)), 0.0f, 1.0f))};
        }
    Image img{ px.data(), n, n, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    Texture2D t = LoadTextureFromImage(img);
    SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    return t;
}

static void MakeTargets(RenderTexture2D* rt, int count, int w, int h)
{
    for (int i = 0; i < count; i++) {
        rt[i] = LoadRenderTexture(w, h);
        SetTextureFilter(rt[i].texture, TEXTURE_FILTER_BILINEAR);   // smooth warping needs linear sampling
        SetTextureWrap(rt[i].texture, TEXTURE_WRAP_CLAMP);
        BeginTextureMode(rt[i]);
        ClearBackground(Color{5, 6, 9, 255});
        EndTextureMode();
    }
}

static void DrawTextShadow(const char* text, int x, int y, int size, Color c)
{
    DrawText(text, x + 1, y + 1, size, Color{0, 0, 0, 170});
    DrawText(text, x, y, size, c);
}

static void DrawTextCentered(const char* text, int cx, int y, int size, Color c)
{
    DrawTextShadow(text, cx - MeasureText(text, size) / 2, y, size, c);
}


// ---------------------------------------------------------------------------------------------
//  LIQUID SIMULATION
// ---------------------------------------------------------------------------------------------
// Advance the oil's lagged surface and return the clip plane (world space) for a vessel.
//   M            vessel -> world (includes scale)
//   centreLocal  vessel centre in its own space
//   shape        0 = cylinder (dims = radius, height, -)   1 = box (dims = full size x, y, z)
//   fill         0..1 how full
//   tau          seconds: thick oil ~2, thin oil ~0.1
static OilPlane UpdateOil(OilSim& s, Matrix M, Vector3 centreLocal, int shape, Vector3 dims, float fill, float tau, float dt)
{
    const Vector3 c0{M.m0, M.m1, M.m2}, c1{M.m4, M.m5, M.m6}, c2{M.m8, M.m9, M.m10};     // local axes in the world, with scale
    const float l0 = fmaxf(Vector3Length(c0), 1e-6f), l1 = fmaxf(Vector3Length(c1), 1e-6f), l2 = fmaxf(Vector3Length(c2), 1e-6f);
    const Vector3 u0 = Vector3Scale(c0, 1.0f / l0), u1 = Vector3Scale(c1, 1.0f / l1), u2 = Vector3Scale(c2, 1.0f / l2);

    // gravity ("up") as seen from inside the vessel; the oil's surface normal chases it with a lag
    Vector3 target = Vector3Normalize(Vector3{ u0.y, u1.y, u2.y });
    if (dt > 0.0f) {
        const float a = 1.0f - expf(-dt / fmaxf(tau, 0.02f));
        const Vector3 prev = s.nLocal;
        s.nLocal = Vector3Normalize(Vector3Add(s.nLocal, Vector3Scale(Vector3Subtract(target, s.nLocal), a)));
        s.ripple = fmaxf(s.ripple * expf(-dt * 1.4f), Vector3Length(Vector3Subtract(s.nLocal, prev)) / dt * 0.25f);
        s.ripple = fminf(s.ripple, 1.0f);
    }
    const Vector3 n = Vector3Normalize(Vector3Add(Vector3Add(Vector3Scale(u0, s.nLocal.x), Vector3Scale(u1, s.nLocal.y)), Vector3Scale(u2, s.nLocal.z)));

    float extent;
    if (shape == 0) {
        const float cosA = fabsf(Vector3DotProduct(n, u1));
        extent = dims.y * l1 * cosA + 2.0f * dims.x * l0 * sqrtf(fmaxf(1.0f - cosA * cosA, 0.0f));
    } else {
        extent = fabsf(Vector3DotProduct(n, u0)) * dims.x * l0 + fabsf(Vector3DotProduct(n, u1)) * dims.y * l1 + fabsf(Vector3DotProduct(n, u2)) * dims.z * l2;
    }
    OilPlane pl;
    pl.n = n;
    pl.p = Vector3Transform(centreLocal, M);
    pl.d = (Clamp(fill, 0.0f, 1.0f) - 0.5f) * extent;
    pl.ripple = s.ripple;
    pl.visc = Clamp((tau - 0.12f) / 2.0f, 0.0f, 1.0f);
    return pl;
}

static void DrawOilMesh(OilGfx& og, Mesh mesh, Matrix xf, const OilPlane& pl, Color col)
{
    SetShaderValue(og.sh, og.locN, &pl.n, SHADER_UNIFORM_VEC3);
    SetShaderValue(og.sh, og.locP, &pl.p, SHADER_UNIFORM_VEC3);
    SetShaderValue(og.sh, og.locD, &pl.d, SHADER_UNIFORM_FLOAT);
    SetShaderValue(og.sh, og.locRip, &pl.ripple, SHADER_UNIFORM_FLOAT);
    SetShaderValue(og.sh, og.locVisc, &pl.visc, SHADER_UNIFORM_FLOAT);
    SetShaderValue(og.sh, og.locTime, &og.time, SHADER_UNIFORM_FLOAT);
    SetShaderValue(og.sh, og.locView, &og.view, SHADER_UNIFORM_VEC3);
    const float c4[4] = { col.r / 255.0f, col.g / 255.0f, col.b / 255.0f, col.a / 255.0f };
    SetShaderValue(og.sh, og.locCol, c4, SHADER_UNIFORM_VEC4);
    DrawMesh(mesh, og.mat, xf);
}

// ---------------------------------------------------------------------------------------------
//  PROCEDURAL PROPS  (units = metres; long axis = +Y, mouthpiece / flame end on top, FRONT faces +Z)
// ---------------------------------------------------------------------------------------------
struct Gfx {
    Mesh      cyl{};          // unit cylinder: radius 1, height 1, base at y = 0
    Mesh      cube{};         // unit cube centred on the origin
    Mesh      quad{};         // unit plane (XZ)
    Material  mat{};          // flat colours
    Material  art{};          // textured quads (stickers / labels)
    Texture2D aceTex{}, fuegoTex{};
};

static void CylPart(Gfx& g, Matrix xf, float r, float h, float y0, Color c)
{
    const Matrix m = MatrixMultiply(MatrixScale(r, h, r), MatrixTranslate(0.0f, y0, 0.0f));
    g.mat.maps[MATERIAL_MAP_ALBEDO].color = c;
    DrawMesh(g.cyl, g.mat, MatrixMultiply(m, xf));
}

static void BoxPart(Gfx& g, Matrix xf, Vector3 size, Vector3 centre, Color c)
{
    const Matrix m = MatrixMultiply(MatrixScale(size.x, size.y, size.z), MatrixTranslate(centre.x, centre.y, centre.z));
    g.mat.maps[MATERIAL_MAP_ALBEDO].color = c;
    DrawMesh(g.cube, g.mat, MatrixMultiply(m, xf));
}

// textured sticker/label quad facing +Z
static void ArtQuad(Gfx& g, Matrix xf, Texture2D tex, float w, float h, Vector3 centre)
{
    g.art.maps[MATERIAL_MAP_ALBEDO].texture = tex;
    g.art.maps[MATERIAL_MAP_ALBEDO].color = WHITE;
    Matrix m = MatrixMultiply(MatrixScale(w, 1.0f, h), MatrixRotateX(PI * 0.5f));
    m = MatrixMultiply(m, MatrixTranslate(centre.x, centre.y, centre.z));
    DrawMesh(g.quad, g.art, MatrixMultiply(m, xf));
}

static const Color kOilColor{255, 205, 50, 225};            // every cart has the same yellow oil

// one oil volume shaped like a thin slab (pod windows)
static void DrawSlab(Gfx& g, OilGfx& og, Matrix xf, Vector3 centre, Vector3 size, float fill, OilSim& sim, float tau, float dt)
{
    const OilPlane pl = UpdateOil(sim, xf, centre, 1, size, fill, tau, dt);
    if (fill <= 0.01f) return;
    const Matrix m = MatrixMultiply(MatrixScale(size.x, size.y, size.z), MatrixTranslate(centre.x, centre.y, centre.z));
    DrawOilMesh(og, g.cube, MatrixMultiply(m, xf), pl, kOilColor);
}

// ---- 510 PEN CART:  battery + screw-on cartridge.  detach 1 = floating above the battery, 0 = screwed on.
static const float kPenLen = 0.13f;
static void DrawPen(Gfx& g, OilGfx& og, Matrix xf, Color body, float oil, float detach, OilSim& sim, float tau, float dt)
{
    const float y = -0.065f;                                                      // bottom of the pen
    const Matrix cx = MatrixMultiply(MatrixRotateY(detach * 9.0f), MatrixTranslate(0.0f, detach * 0.035f, 0.0f));
    const Matrix xc = MatrixMultiply(cx, xf);                                     // the cartridge's own frame
    CylPart(g, xf, 0.0050f, 0.066f, y,           body);                           // battery
    CylPart(g, xf, 0.0042f, 0.0016f, y - 0.0004f, Color{40, 40, 44, 255});        // LED window (dark when off)
    CylPart(g, xf, 0.0053f, 0.003f, y + 0.066f,  Color{185, 188, 195, 255});      // threaded ring
    CylPart(g, xc, 0.0034f, 0.006f, y + 0.069f,  Color{150, 152, 160, 255});      // cartridge: connector
    CylPart(g, xc, 0.0012f, 0.036f, y + 0.069f,  Color{55, 55, 62, 255});         // wick (seen through the oil)
    CylPart(g, xc, 0.0050f, 0.004f, y + 0.105f,  Color{185, 188, 195, 255});      // tank cap
    CylPart(g, xc, 0.0043f, 0.012f, y + 0.109f,  Color{245, 245, 248, 255});      // mouthpiece
    CylPart(g, xc, 0.0034f, 0.009f, y + 0.121f,  Color{245, 245, 248, 255});      // tip
    rlDisableDepthMask();
    const OilPlane pl = UpdateOil(sim, xc, Vector3{0.0f, y + 0.070f + 0.017f, 0.0f}, 0, Vector3{0.0041f, 0.034f, 0.0f}, oil, tau, dt);
    if (oil > 0.01f) {
        const Matrix m = MatrixMultiply(MatrixScale(0.0041f, 0.034f, 0.0041f), MatrixTranslate(0.0f, y + 0.070f, 0.0f));
        DrawOilMesh(og, g.cyl, MatrixMultiply(m, xc), pl, kOilColor);
    }
    CylPart(g, xc, 0.0047f, 0.036f, y + 0.069f, Color{190, 225, 235, 70});        // glass tank
    rlEnableDepthMask();
}

// ---- ACE ULTRA PREMIUM: gold chrome pod, one oil window
static const float kAceLen = 0.078f;
static void DrawAce(Gfx& g, OilGfx& og, Matrix xf, float oil, OilSim& sim, float tau, float dt)
{
    BoxPart(g, xf, Vector3{0.032f, 0.078f, 0.011f}, Vector3{0, 0, 0}, Color{236, 190, 66, 255});
    BoxPart(g, xf, Vector3{0.014f, 0.010f, 0.008f}, Vector3{0, 0.044f, 0}, Color{40, 36, 30, 255});          // mouthpiece
    rlDisableDepthMask();
    DrawSlab(g, og, xf, Vector3{0.0f, 0.0122f, 0.0062f}, Vector3{0.019f, 0.0299f, 0.0016f}, oil, sim, tau, dt);
    ArtQuad(g, xf, g.aceTex, 0.032f, 0.078f, Vector3{0.0f, 0.0f, 0.0072f});
    rlEnableDepthMask();
}

// ---- FUEGO: purple disposable, DUAL chamber (two windows = two strains)
static const float kFuegoLen = 0.086f;
static void DrawFuego(Gfx& g, OilGfx& og, Matrix xf, const float oil[2], OilSim sim[2], float tau, float dt)
{
    BoxPart(g, xf, Vector3{0.044f, 0.086f, 0.018f}, Vector3{0, 0, 0}, Color{166, 150, 232, 255});
    BoxPart(g, xf, Vector3{0.016f, 0.010f, 0.012f}, Vector3{0, 0.048f, 0}, Color{150, 134, 218, 255});       // mouthpiece
    rlDisableDepthMask();
    DrawSlab(g, og, xf, Vector3{-0.0095f, 0.0192f, 0.0096f}, Vector3{0.0175f, 0.0175f, 0.0016f}, oil[0], sim[0], tau, dt);
    DrawSlab(g, og, xf, Vector3{ 0.0095f, 0.0192f, 0.0096f}, Vector3{0.0175f, 0.0175f, 0.0016f}, oil[1], sim[1], tau, dt);
    ArtQuad(g, xf, g.fuegoTex, 0.044f, 0.086f, Vector3{0.0f, 0.0f, 0.0108f});
    rlEnableDepthMask();
}

static const float kLighterLen = 0.058f;
static void DrawLighter(Gfx& g, Matrix xf, Color body)
{
    BoxPart(g, xf, Vector3{0.026f, 0.040f, 0.012f}, Vector3{0.0f, -0.009f, 0.0f}, body);                  // body
    BoxPart(g, xf, Vector3{0.0275f, 0.004f, 0.0125f}, Vector3{0.0f, 0.012f, 0.0f}, Color{190, 192, 198, 255}); // collar
    BoxPart(g, xf, Vector3{0.024f, 0.013f, 0.010f}, Vector3{0.0f, 0.0205f, 0.0f}, Color{170, 172, 180, 255});  // head
    CylPart(g, xf, 0.0042f, 0.003f, 0.027f, Color{60, 60, 66, 255});                                           // flint wheel
}

// ---- the rolling table: table, flower jar, papers, grinder, ashtray  (world space)
static const Vector3 kTablePos{0.95f, 0.0f, 2.60f};
static void DrawTable(Gfx& g, float jarFill, Color jarTint)
{
    const Matrix I = MatrixIdentity();
    const Color wood{92, 62, 44, 255};
    BoxPart(g, I, Vector3{0.90f, 0.04f, 0.55f}, Vector3{kTablePos.x, 0.48f, kTablePos.z}, wood);
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2)
            BoxPart(g, I, Vector3{0.05f, 0.46f, 0.05f}, Vector3{kTablePos.x + sx * 0.40f, 0.23f, kTablePos.z + sz * 0.23f}, Color{60, 42, 30, 255});
    const float ty = 0.50f;
    // flower jar (glass + nugs; the level drops as you roll)
    const Vector3 jp{kTablePos.x - 0.20f, ty, kTablePos.z - 0.10f};
    CylPart(g, MatrixTranslate(jp.x, jp.y, jp.z), 0.036f, 0.085f * Clamp(jarFill, 0.0f, 1.0f) + 0.002f, 0.002f, jarTint);   // the flower
    CylPart(g, MatrixTranslate(jp.x, jp.y, jp.z), 0.040f, 0.012f, 0.088f, Color{25, 25, 28, 255});                           // lid
    rlDisableDepthMask();
    CylPart(g, MatrixTranslate(jp.x, jp.y, jp.z), 0.039f, 0.088f, 0.0f, Color{200, 225, 230, 55});                           // glass
    rlEnableDepthMask();
    BoxPart(g, I, Vector3{0.10f, 0.012f, 0.055f}, Vector3{kTablePos.x + 0.05f, ty + 0.006f, kTablePos.z - 0.10f}, Color{70, 120, 200, 255});   // papers
    CylPart(g, MatrixTranslate(kTablePos.x + 0.22f, ty, kTablePos.z + 0.10f), 0.032f, 0.030f, 0.0f, Color{50, 52, 58, 255});               // grinder
    CylPart(g, MatrixTranslate(kTablePos.x - 0.18f, ty, kTablePos.z + 0.14f), 0.045f, 0.014f, 0.0f, Color{120, 122, 128, 255});            // ashtray
}

// ---- WHISKEY: the bottle model is clear glass; the liquid inside is the same shell, shrunk, clipped and sloshing
static void DrawWhiskey(const Prop& p, OilGfx& og, Matrix xf, float vol, OilSim& sim, float dt)
{
    DrawProp(p, xf);
    const float fill = 0.05f + 0.66f * Clamp(vol, 0.0f, 1.0f);
    const OilPlane pl = UpdateOil(sim, xf, p.center, 1, p.size, fill, 0.30f, dt);
    if (vol <= 0.01f) return;
    const Matrix shrink = MatrixMultiply(MatrixMultiply(MatrixTranslate(-p.center.x, -p.center.y, -p.center.z), MatrixScale(0.93f, 0.985f, 0.93f)),
                                         MatrixTranslate(p.center.x, p.center.y, p.center.z));
    rlDisableDepthMask();
    for (int i = 0; i < p.model.meshCount; i++) {
        const Material& mat = p.model.materials[p.model.meshMaterial[i]];
        if (mat.maps[MATERIAL_MAP_ALBEDO].color.a == 255) continue;                    // only the glass shell
        DrawOilMesh(og, p.model.meshes[i], MatrixMultiply(shrink, xf), pl, Color{196, 98, 24, 235});
    }
    rlEnableDepthMask();
}

// ---------------------------------------------------------------------------------------------
//  PETER'S BODY (first person).  peter_fp.glb = torso + arms; peter_fp_keys.bin = every key pose
//  (vertex positions/normals + where the held item sits).  Each frame we blend
//      REST -> HOLD -> USE -> X   (X = inspect for the cart, "lighting it" for the joint)
// ---------------------------------------------------------------------------------------------
struct FPBody {
    Model model{};
    bool  ok = false;
    int   numKeys = 0;
    std::vector<int>   counts;
    std::vector<float> itemPose;                               // [key*12]: rightCentre(3) rightAxis(3) leftCentre(3) leftAxis(3), camera space
    std::vector<std::vector<std::vector<float>>> pos, nrm;     // [key][mesh][3*count]
};

static int KeyHold(int slot) { return 1 + 3 * slot; }
static int KeyUse(int slot)  { return 2 + 3 * slot; }
static int KeyX(int slot)    { return 3 + 3 * slot; }

static FPBody LoadFPBody(Shader lit)
{
    FPBody b;
    b.model = LoadModel(FindAsset("peter_fp.glb").c_str());
    if (b.model.meshCount <= 0) { TraceLog(LOG_WARNING, "CHILLVOID: peter_fp.glb missing - no arms"); return b; }
    for (int i = 0; i < b.model.materialCount; i++) b.model.materials[i].shader = lit;

    int size = 0;
    unsigned char* d = LoadFileData(FindAsset("peter_fp_keys.bin").c_str(), &size);
    if (!d || size < 8) { TraceLog(LOG_WARNING, "CHILLVOID: peter_fp_keys.bin missing - arms won't animate"); if (d) UnloadFileData(d); return b; }

    int numKeys = 0, numMeshes = 0;
    memcpy(&numKeys, d, 4); memcpy(&numMeshes, d + 4, 4);
    size_t o = 8;
    b.counts.resize((size_t)numMeshes);
    memcpy(b.counts.data(), d + o, 4 * (size_t)numMeshes); o += 4 * (size_t)numMeshes;
    bool good = (numMeshes == b.model.meshCount) && numKeys >= 1 + 3 * SLOT_COUNT;
    for (int m = 0; good && m < numMeshes; m++) good = (b.counts[(size_t)m] == b.model.meshes[m].vertexCount);
    if (!good) { TraceLog(LOG_WARNING, "CHILLVOID: arm data doesn't match the arm model (re-run tools/prep_fp.py)"); UnloadFileData(d); return b; }

    b.numKeys = numKeys;
    b.itemPose.resize((size_t)numKeys * 12);
    b.pos.assign((size_t)numKeys, std::vector<std::vector<float>>((size_t)numMeshes));
    b.nrm.assign((size_t)numKeys, std::vector<std::vector<float>>((size_t)numMeshes));
    for (int k = 0; k < numKeys; k++) {
        memcpy(&b.itemPose[(size_t)k * 12], d + o, 48); o += 48;
        for (int m = 0; m < numMeshes; m++) {
            const size_t n = 3 * (size_t)b.counts[(size_t)m];
            b.pos[(size_t)k][(size_t)m].resize(n); b.nrm[(size_t)k][(size_t)m].resize(n);
            memcpy(b.pos[(size_t)k][(size_t)m].data(), d + o, 4 * n); o += 4 * n;
            memcpy(b.nrm[(size_t)k][(size_t)m].data(), d + o, 4 * n); o += 4 * n;
        }
    }
    UnloadFileData(d);
    b.ok = true;
    return b;
}

// pose = lerp( lerp( lerp(REST, HOLD, eq), USE, use), X, xa )
static void PoseFPBody(FPBody& b, int kH, int kU, int kX, float eq, float use, float xa)
{
    if (!b.ok) return;
    for (int m = 0; m < b.model.meshCount; m++) {
        Mesh& mesh = b.model.meshes[m];
        const size_t n = 3 * (size_t)b.counts[(size_t)m];
        const std::vector<float> &r = b.pos[0][(size_t)m], &h = b.pos[(size_t)kH][(size_t)m], &u = b.pos[(size_t)kU][(size_t)m], &x = b.pos[(size_t)kX][(size_t)m];
        const std::vector<float> &rn = b.nrm[0][(size_t)m], &hn = b.nrm[(size_t)kH][(size_t)m], &un = b.nrm[(size_t)kU][(size_t)m], &xn = b.nrm[(size_t)kX][(size_t)m];
        for (size_t i = 0; i < n; i++) {
            mesh.vertices[i] = Lerp(Lerp(Lerp(r[i], h[i], eq), u[i], use), x[i], xa);
            mesh.normals[i]  = Lerp(Lerp(Lerp(rn[i], hn[i], eq), un[i], use), xn[i], xa);
        }
        UpdateMeshBuffer(mesh, 0, mesh.vertices, (int)(n * sizeof(float)), 0);
        UpdateMeshBuffer(mesh, 2, mesh.normals,  (int)(n * sizeof(float)), 0);
    }
}

// where the item in the RIGHT hand (and the lighter in the LEFT, during "lighting") sit, camera space
struct HeldPose { Vector3 c, a, lc, la; };
static HeldPose BlendHeld(const FPBody& b, int kH, int kU, int kX, float eq, float use, float xa)
{
    HeldPose hp{ Vector3{0.20f, -0.17f, -0.34f}, Vector3{0, 1, 0}, Vector3{0, 0, 0}, Vector3{0, 1, 0} };
    if (!b.ok) return hp;
    auto g = [&](int k, int o) { return Vector3{ b.itemPose[(size_t)k * 12 + (size_t)o], b.itemPose[(size_t)k * 12 + (size_t)o + 1], b.itemPose[(size_t)k * 12 + (size_t)o + 2] }; };
    auto blend = [&](int o) {
        Vector3 v = Vector3Lerp(g(0, o), g(kH, o), eq);
        v = Vector3Lerp(v, g(kU, o), use);
        return Vector3Lerp(v, g(kX, o), xa);
    };
    hp.c  = blend(0);
    hp.a  = Vector3Normalize(blend(3));
    hp.lc = g(kX, 6);
    hp.la = Vector3Normalize(g(kX, 9));
    return hp;
}

// ---------------------------------------------------------------------------------------------
//  smoke emitters.  One hit is a SMALL thin cloud; most of the smoke goes into the room's haze and lingers.
// ---------------------------------------------------------------------------------------------
static void EmitSmoke(std::vector<Puff>& v, Vector3 mouth, Vector3 fwd, Vector3 right, float k, float sizeScale,
                      Color tint, Vector3 inherit, float& haze, float hazeAdd, float life0, float life1)
{
    Puff p;
    p.pos = Vector3Add(mouth, Vector3Add(Vector3Scale(right, RandRange(-0.015f, 0.015f)), Vector3{0.0f, RandRange(-0.015f, 0.015f), 0.0f}));
    Vector3 dir = Vector3Add(fwd, Vector3Add(Vector3Scale(right, RandRange(-0.16f, 0.16f)), Vector3{0.0f, RandRange(-0.02f, 0.18f), 0.0f}));
    dir = Vector3Normalize(dir);
    const float spd = RandRange(0.30f, 0.80f) * (0.55f + 0.45f * k);
    p.vel = Vector3Add(Vector3Scale(dir, spd), inherit);
    p.age = 0.0f; p.life = RandRange(life0, life1);
    p.size0 = RandRange(0.04f, 0.08f);
    p.size1 = RandRange(0.30f, 0.70f) * (0.6f + 0.6f * sizeScale);
    p.rot = RandRange(0.0f, 360.0f); p.rotVel = RandRange(-14.0f, 14.0f);
    p.seed = RandRange(0.0f, 6.28f); p.strength = 0.85f; p.drag = 1.35f; p.aux = 0.0f;
    p.tex = GetRandomValue(0, 2); p.tag = 0; p.tint = tint;
    v.push_back(p);
    haze = fminf(1.0f, haze + hazeAdd);                           // the rest of it hangs in the room
}

static void EmitRing(std::vector<Puff>& v, Vector3 mouth, Vector3 fwd, Color tint, Vector3 inherit)
{
    Puff p;
    p.pos = mouth;
    p.vel = Vector3Add(Vector3Scale(fwd, 0.85f), inherit);
    p.age = 0.0f; p.life = 4.0f;
    p.size0 = 0.09f; p.size1 = 0.50f;
    p.rot = 0.0f; p.rotVel = 0.0f; p.seed = RandRange(0.0f, 6.28f);
    p.strength = 2.0f; p.drag = 0.45f; p.aux = 0.0f; p.tex = 3; p.tag = 0; p.tint = tint;
    v.push_back(p);
}

static void EmitWisp(std::vector<Puff>& v, Vector3 at, Vector3 inherit, float& haze)
{
    Puff p;
    p.pos = at;
    p.vel = Vector3Add(Vector3{RandRange(-0.03f, 0.03f), RandRange(0.08f, 0.15f), RandRange(-0.03f, 0.03f)}, inherit);
    p.age = 0.0f; p.life = RandRange(3.2f, 5.5f);
    p.size0 = 0.012f; p.size1 = RandRange(0.10f, 0.22f);
    p.rot = RandRange(0.0f, 360.0f); p.rotVel = RandRange(-10.0f, 10.0f); p.seed = RandRange(0.0f, 6.28f);
    p.strength = 0.40f; p.drag = 0.6f; p.aux = 0.0f; p.tex = GetRandomValue(0, 2); p.tag = 0; p.tint = Color{215, 225, 235, 255};
    v.push_back(p);
    haze = fminf(1.0f, haze + 0.000035f);                          // a burning joint slowly fills the room too
}

// ghost: a dense little cloud that hovers, then gets pulled back toward your mouth
static void EmitGhost(std::vector<Puff>& v, Vector3 at, Vector3 fwd, Color tint)
{
    Puff p;
    p.pos = Vector3Add(at, Vector3{RandRange(-0.03f, 0.03f), RandRange(-0.025f, 0.025f), RandRange(-0.03f, 0.03f)});
    p.vel = Vector3Scale(fwd, RandRange(0.03f, 0.10f));
    p.age = 0.0f; p.life = 2.6f;
    p.size0 = 0.07f; p.size1 = RandRange(0.16f, 0.24f);
    p.rot = RandRange(0.0f, 360.0f); p.rotVel = RandRange(-8.0f, 8.0f); p.seed = RandRange(0.0f, 6.28f);
    p.strength = 1.5f; p.drag = 2.2f; p.aux = 1.05f; p.tex = GetRandomValue(0, 2); p.tag = 2; p.tint = tint;      // aux = hover time
    v.push_back(p);
}

static void SpawnAmbient(std::vector<Puff>& v)
{
    Puff p;
    p.pos = Vector3{ RandRange(-1.6f, 1.6f), 0.6f + 1.9f * sqrtf(Rand01()), RandRange(-1.4f, 3.5f) };   // pools near the ceiling
    p.vel = Vector3{ RandRange(-0.02f, 0.02f), RandRange(-0.005f, 0.012f), RandRange(-0.02f, 0.02f) };
    p.age = 0.0f; p.life = RandRange(30.0f, 60.0f);
    p.size0 = 0.8f; p.size1 = RandRange(1.3f, 2.5f);
    p.rot = RandRange(0.0f, 360.0f); p.rotVel = RandRange(-2.0f, 2.0f); p.seed = RandRange(0.0f, 6.28f);
    p.strength = 0.55f; p.drag = 0.15f; p.aux = 0.0f; p.tex = GetRandomValue(0, 2); p.tag = 1; p.tint = Color{205, 212, 218, 255};
    v.push_back(p);
}

static const char* Ordinal(int n)
{
    static const char* w[] = { "Zeroth", "First", "Second", "Third", "Fourth", "Fifth", "Sixth", "Seventh", "Eighth", "Ninth", "Tenth" };
    return (n >= 0 && n <= 10) ? w[n] : TextFormat("#%d", n);
}

static std::string CartTitle(const Cart& c)
{
    const char* design = c.design == D_ACE ? "Ace Ultra Premium" : (c.design == D_FUEGO ? "Dual Chamber Fuego" : "510 Cart");
    if (c.sB >= 0) return std::string(design) + ": " + kStrains[c.sA].name + " x " + kStrains[c.sB].name + "  (" + kStrains[c.sA].type + " / " + kStrains[c.sB].type + ")";
    return std::string(design) + ": " + kStrains[c.sA].name + "  (" + kStrains[c.sA].type + ")";
}

static Color TypeColor(const char* type)
{
    if (type[0] == 'I') return Color{190, 140, 255, 255};
    if (type[0] == 'S') return Color{255, 232, 120, 255};
    return Color{140, 235, 150, 255};
}

// =================================================================================================
//  MAIN
// =================================================================================================
int main()
{
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    InitWindow(1280, 720, "Chill Void");
    SetExitKey(KEY_NULL);
    SetTargetFPS(144);
    InitAudioDevice();
    const bool audioOk = IsAudioDeviceReady();

    // ---------------------------------------------------------------- shaders
    Shader lit     = LoadShaderFromMemory(kLitVS, kLitFS);
    Shader oilSh   = LoadShaderFromMemory(kLitVS, kOilFS);
    Shader trailSh = LoadShaderFromMemory(nullptr, kTrailFS);
    Shader postSh  = LoadShaderFromMemory(nullptr, kPostFS);
    for (const Shader* s : { &lit, &oilSh, &trailSh, &postSh })
        if (s->id == rlGetShaderIdDefault()) TraceLog(LOG_ERROR, "CHILLVOID: a shader failed to compile (see log above)");
    g_lit = lit;
    lit.locs[SHADER_LOC_MAP_EMISSION] = GetShaderLocation(lit, "texEmission");
    g_locEmitOn   = GetShaderLocation(lit, "emitOn");
    g_locAlphaCut = GetShaderLocation(lit, "alphaCut");
    g_locGlow     = GetShaderLocation(lit, "glow");
    g_locFlipV    = GetShaderLocation(lit, "emitFlipV");
    const int locViewPos = GetShaderLocation(lit, "viewPos");

    OilGfx og;
    og.sh = oilSh;
    og.locN = GetShaderLocation(oilSh, "oilN"); og.locP = GetShaderLocation(oilSh, "oilP"); og.locD = GetShaderLocation(oilSh, "oilD");
    og.locRip = GetShaderLocation(oilSh, "oilRipple"); og.locCol = GetShaderLocation(oilSh, "oilCol"); og.locVisc = GetShaderLocation(oilSh, "visc");
    og.locTime = GetShaderLocation(oilSh, "time"); og.locView = GetShaderLocation(oilSh, "viewPos");
    og.mat = LoadMaterialDefault(); og.mat.shader = oilSh;
    const Vector3 lightDirV = Vector3Normalize(Vector3{-0.30f, -0.90f, -0.20f});
    SetShaderValue(oilSh, GetShaderLocation(oilSh, "lightDir"), &lightDirV, SHADER_UNIFORM_VEC3);

    const int locTrail = GetShaderLocation(trailSh, "trail"), locZoom = GetShaderLocation(trailSh, "zoom");
    const int locPrevTex = GetShaderLocation(trailSh, "texture1");
    const int locTime = GetShaderLocation(postSh, "time"), locWeed = GetShaderLocation(postSh, "weed");
    const int locBooze = GetShaderLocation(postSh, "booze"), locNic = GetShaderLocation(postSh, "nic");
    const int locRush = GetShaderLocation(postSh, "rush"), locHaze = GetShaderLocation(postSh, "haze");
    const int locLed = GetShaderLocation(postSh, "ledFlash"), locCough = GetShaderLocation(postSh, "cough");
    const int locWSleepy = GetShaderLocation(postSh, "wSleepy"), locWEnergy = GetShaderLocation(postSh, "wEnergy");
    const int locWWarp = GetShaderLocation(postSh, "wWarp"), locWSat = GetShaderLocation(postSh, "wSat");
    const int locWRed = GetShaderLocation(postSh, "wRed"), locWSoft = GetShaderLocation(postSh, "wSoft");
    const int locWTint = GetShaderLocation(postSh, "wTint");

    {   // the room's lighting: dim violet ambient + four neon point lights
        const Vector3 sunCol{0.20f, 0.16f, 0.28f}, ambLow{0.11f, 0.09f, 0.16f}, ambHigh{0.32f, 0.27f, 0.40f};
        const float emit = 1.6f, zero = 0.0f;
        const float plPos[12] = {  1.45f, 1.90f, 0.70f,     0.0f, 2.20f, 0.00f,     0.0f, 1.80f, -1.80f,     0.0f, 1.60f, 2.60f };
        const float plCol[12] = {  1.10f, 0.28f, 0.75f,     0.80f, 0.62f, 0.50f,    0.60f, 0.22f, 1.00f,     0.28f, 0.50f, 1.00f };
        SetShaderValue(lit, GetShaderLocation(lit, "lightDir"), &lightDirV, SHADER_UNIFORM_VEC3);
        SetShaderValue(lit, GetShaderLocation(lit, "sunCol"), &sunCol, SHADER_UNIFORM_VEC3);
        SetShaderValue(lit, GetShaderLocation(lit, "ambLow"), &ambLow, SHADER_UNIFORM_VEC3);
        SetShaderValue(lit, GetShaderLocation(lit, "ambHigh"), &ambHigh, SHADER_UNIFORM_VEC3);
        SetShaderValue(lit, GetShaderLocation(lit, "emitStrength"), &emit, SHADER_UNIFORM_FLOAT);
        SetShaderValueV(lit, GetShaderLocation(lit, "plPos[0]"), plPos, SHADER_UNIFORM_VEC3, 4);
        SetShaderValueV(lit, GetShaderLocation(lit, "plCol[0]"), plCol, SHADER_UNIFORM_VEC3, 4);
        SetShaderValue(lit, g_locAlphaCut, &zero, SHADER_UNIFORM_FLOAT);
        SetShaderValue(lit, g_locEmitOn, &zero, SHADER_UNIFORM_FLOAT);
        SetShaderValue(lit, g_locFlipV, &zero, SHADER_UNIFORM_FLOAT);
        SetGlow(Vector3{0, 0, 0});
    }

    // ---------------------------------------------------------------- world, props, textures
    Prop room = LoadProp("room.glb", lit);
    FPBody body = LoadFPBody(lit);                     // YOU: Peter's arms, seen from his eyes

    Gfx gfx;
    gfx.cyl = GenMeshCylinder(1.0f, 1.0f, 28);
    gfx.cube = GenMeshCube(1.0f, 1.0f, 1.0f);
    gfx.quad = GenMeshPlane(1.0f, 1.0f, 1, 1);
    gfx.mat = LoadMaterialDefault(); gfx.mat.shader = lit;
    gfx.art = LoadMaterialDefault(); gfx.art.shader = lit;
    gfx.aceTex = LoadTexture(FindAsset("ace_front.png").c_str());
    gfx.fuegoTex = LoadTexture(FindAsset("fuego_front.png").c_str());
    SetTextureFilter(gfx.aceTex, TEXTURE_FILTER_BILINEAR); SetTextureFilter(gfx.fuegoTex, TEXTURE_FILTER_BILINEAR);

    Texture2D smokeTex[4] = { MakeSmokeTexture(256, 11u), MakeSmokeTexture(256, 47u), MakeSmokeTexture(256, 93u), MakeRingTexture(256, 5u) };
    Texture2D glowTex = MakeGlowTexture(128);

    // the slushie's live screen: drawn into a small texture every frame and laid over the model's screen area
    RenderTexture2D screenRT = LoadRenderTexture(192, 1024);
    SetTextureFilter(screenRT.texture, TEXTURE_FILTER_BILINEAR);
    Mesh screenQuad = GenMeshPlane(1.0f, 1.0f, 1, 1);
    Material screenMat = LoadMaterialDefault();
    screenMat.shader = lit;
    screenMat.maps[MATERIAL_MAP_ALBEDO].color = BLACK;
    screenMat.maps[MATERIAL_MAP_EMISSION].texture = screenRT.texture;
    screenMat.maps[MATERIAL_MAP_EMISSION].color = WHITE;

    // ---------------------------------------------------------------- audio
    enum { S_INHALE, S_EXHALE, S_COUGH1, S_COUGH2, S_COUGH3, S_FLICK, S_FLAME, S_CRACKLE, S_GULP, S_PAPER, S_NOTIFY, S_BLINK, S_SCREW, S_COUNT };
    const char* sfxFiles[S_COUNT] = { "audio/inhale.wav", "audio/exhale.wav", "audio/cough_1.wav", "audio/cough_2.wav", "audio/cough_3.wav",
                                      "audio/lighter_flick.wav", "audio/flame.wav", "audio/crackle.wav", "audio/gulp.wav", "audio/paper.wav",
                                      "audio/notify.wav", "audio/blink.wav", "audio/screw.wav" };
    Sound sfx[S_COUNT]{};
    Music musChill{}, musGeek{};
    if (audioOk) {
        for (int i = 0; i < S_COUNT; i++) sfx[i] = LoadSound(FindAsset(sfxFiles[i]).c_str());
        musChill = LoadMusicStream(FindAsset("audio/music_chill.wav").c_str());
        musGeek  = LoadMusicStream(FindAsset("audio/music_geeked.wav").c_str());
        if (musChill.frameCount > 0) { SetMusicVolume(musChill, 0.0f); PlayMusicStream(musChill); }
        if (musGeek.frameCount > 0)  { SetMusicVolume(musGeek, 0.0f);  PlayMusicStream(musGeek); }
    }
    auto play = [&](int id, float vol, float pitch) {
        if (!audioOk || sfx[id].frameCount == 0) return;
        SetSoundVolume(sfx[id], vol); SetSoundPitch(sfx[id], pitch); PlaySound(sfx[id]);
    };
    auto stopSfx = [&](int id) { if (audioOk && sfx[id].frameCount > 0 && IsSoundPlaying(sfx[id])) StopSound(sfx[id]); };
    auto playing = [&](int id) { return audioOk && sfx[id].frameCount > 0 && IsSoundPlaying(sfx[id]); };

    // ---------------------------------------------------------------- the five hotbar slots
    Item items[SLOT_COUNT];
    {
        Item& it = items[SLOT_CART];                         // used for every cart design; per-design size below
        it.name = "Cart"; it.feel = "dreamy"; it.procedural = true; it.accent = Color{255, 205, 60, 255};
        it.heldLen = 0.15f; it.sub = SUB_WEED; it.raiseTime = 0.45f; it.maxHold = 7.0f; it.dose = 0.34f;
        it.exhale = 1.3f; it.puffSize = 0.55f; it.rate = 34.0f; it.hazeAdd = 0.0018f; it.life0 = 5.0f; it.life1 = 9.0f;
        it.puffTint = Color{225, 240, 222, 255};
    }
    {
        Item& it = items[SLOT_WHISKEY];
        it.name = "Whiskey"; it.file = "whiskey.glb"; it.feel = "woozy"; it.accent = Color{255, 170, 70, 255};
        it.heldLen = 0.30f; it.sub = SUB_BOOZE; it.raiseTime = 0.70f; it.maxHold = 2.0f; it.dose = 0.30f;
    }
    {
        Item& it = items[SLOT_NIC];
        it.name = "Slushie"; it.file = "nicvape.glb"; it.feel = "buzz"; it.accent = Color{90, 175, 255, 255};
        it.heldLen = 0.13f; it.sub = SUB_NIC; it.raiseTime = 0.30f; it.maxHold = 1.3f; it.dose = 0.50f;
        it.exhale = 0.9f; it.puffSize = 0.40f; it.rate = 26.0f; it.hazeAdd = 0.00015f; it.life0 = 2.4f; it.life1 = 4.2f;   // vapour thins out fast
        it.puffTint = Color{235, 240, 255, 255};
    }
    {
        Item& it = items[SLOT_JOINT];
        it.name = "Joint"; it.file = "joint.glb"; it.feel = "stoney"; it.accent = Color{170, 235, 120, 255};
        it.heldLen = 0.11f; it.sub = SUB_WEED; it.raiseTime = 0.40f; it.maxHold = 2.6f; it.dose = 0.26f;
        it.exhale = 1.9f; it.puffSize = 0.80f; it.rate = 46.0f; it.hazeAdd = 0.0016f; it.life0 = 6.0f; it.life1 = 11.0f;
        it.puffTint = Color{225, 232, 222, 255};
    }
    {
        Item& it = items[SLOT_LIGHTER];
        it.name = "Lighter"; it.feel = ""; it.procedural = true; it.accent = Color{240, 150, 60, 255};
        it.heldLen = 0.058f; it.sub = -1; it.raiseTime = 0.20f;
    }
    for (Item& it : items) if (!it.procedural) it.prop = LoadProp(it.file, lit);

    // feels:  creeping & long  /  medium wave  /  instant & short   (weed's tau + decay get set by the STRAIN you smoke)
    Substance sub[SUB_COUNT] = {
        { 0, 0, 4.5f, 1.0f / 100.0f },
        { 0, 0, 2.2f, 1.0f / 110.0f },
        { 0, 0, 0.35f, 1.0f / 24.0f },
    };
    float rush = 0.0f;
    Style curStyle{ 0.0f, 0.0f, 0.6f, 0.6f, 1.0f, 0.5f, 0.1f, 1.0f, 1.0f, 1.0f, 1.0f, 4.5f, 100.0f, 0.1f };

    // ---------------------------------------------------------------- inventory: stash + bag
    Cart stash[8];
    auto makeStash = [&]() {
        struct Def { int design, a, b; float q; };
        const Def defs[8] = { {D_PEN, 0, -1, 0.90f}, {D_PEN, 2, -1, 0.60f}, {D_PEN, 3, -1, 0.18f}, {D_ACE, 5, -1, 0.95f},
                              {D_FUEGO, 0, 1, 0.72f}, {D_PEN, 4, -1, 0.50f}, {D_PEN, 6, -1, 0.80f}, {D_ACE, 1, -1, 0.35f} };
        for (int i = 0; i < 8; i++) {
            Cart& c = stash[i];
            c.design = defs[i].design; c.sA = defs[i].a; c.sB = defs[i].b;
            c.q = Clamp(defs[i].q + RandRange(-0.05f, 0.05f), 0.02f, 0.98f);
            c.oil[0] = 1.0f; c.oil[1] = (c.sB >= 0) ? 1.0f : 0.0f;
            c.attached = (c.design != D_PEN); c.tasted = false; c.chamber = 0;
        }
    };
    makeStash();
    int bag[3] = { 3, 0, 4 };                                   // which stash carts are in your bag (slots A, B, C)
    int curCart = 0;
    Joint joints[3] = { {0, false, 0, 0.5f}, {0, false, 0, 0.5f}, {0, false, 0, 0.5f} };
    int jointCount = 0, curJoint = 0;
    float whiskeyVol = 1.0f, lighterFuel = 1.0f, nicPuffs = 15000.0f;
    int stockSlushie = 3, stockWhiskey = 3, stockLighter = 2;
    float jarGrams = 3.5f; int jarStrain = 0;
    const Color cartBodies[3] = { Color{215, 70, 60, 255}, Color{55, 165, 170, 255}, Color{150, 90, 210, 255} };
    OilSim cartSim[2], whiskeySim;

    // ---------------------------------------------------------------- you + the room
    Vector3 pos{-0.5f, 0.0f, 3.10f};
    Vector3 vel{0, 0, 0};
    float yaw = PI, pitch = -0.05f;
    Vector2 lookSmooth{0, 0};
    float walkPhase = 0.0f, speedNorm = 0.0f, groundNow = 0.0f;
    const Vector3 stashPoint{1.76f, 1.0f, 3.25f};

    // ---------------------------------------------------------------- use / state machine
    int   equipped = -1, lastEquipped = -1;
    float equipAmt = 1.0f;
    float useAmt = 0.0f, holdTime = 0.0f, cooldown = 0.0f;
    float xAmt = 0.0f;
    bool  inhaling = false, inspecting = false;
    float inspectT = 0.0f, inspectTilt = 0.0f, lightingT = 0.0f, screwAmt = 0.0f, ledLevel = 0.0f, blinkT = 0.0f;
    bool  screwing = false, flameOn = false, wasFlame = false;
    float exhaleTimer = 0.0f, exhaleTotal = 1.0f, exhaleSize = 0.0f; Color exhaleTint = WHITE;
    float exhaleRate = 30.0f, exhaleHaze = 0.0006f, exhaleLife0 = 4.0f, exhaleLife1 = 8.0f;
    int   trick = 0, ringsLeft = 0; float ringTimer = 0.0f, dragonT = 0.0f;                     // 0 none, 1 rings, 2 ghost, 3 dragon
    bool  seenTrick[4] = { true, false, false, false };
    float hazeLevel = 0.0f, wispAcc = 0.0f, ambientAcc = 0.0f, nextCough = 12.0f, coughFx = 0.0f;
    int   coughQueue = 0, blinkers = 0, tokes = 0;
    float coughTick = 0.0f;
    std::vector<float> cartHits, jointHits;
    bool  hotboxNotified = false, contactNotified = false;

    std::vector<Puff> puffs;
    std::vector<Glow> glows;
    std::vector<Notif> notifs;
    std::string toast; float toastTimer = 0.0f;
    std::string banner; Color bannerCol = WHITE; float bannerT = 0.0f;

    // stash menu + rolling table
    bool stashOpen = false; int stashSlot = 0;
    bool rolling = false; int rollStage = 0;
    float rollFill = 0.0f, rollProg = 0.0f, rollEven = 0.0f, rollTime = 0.0f, sealPos = 0.0f, sealDir = 1.0f;
    float scoreFill = 0.0f, scoreRoll = 0.0f, scoreSeal = 0.0f; bool rollWasDown = false;

    bool paused = false, quit = false, showHelp = true;
    int  skipMouse = 3;
    DisableCursor();

    int rtW = GetScreenWidth(), rtH = GetScreenHeight();
    RenderTexture2D sceneRT[1], accumRT[2];
    MakeTargets(sceneRT, 1, rtW, rtH);
    MakeTargets(accumRT, 2, rtW, rtH);
    RenderTexture2D scene = sceneRT[0], accum = accumRT[0], prev = accumRT[1];

    // ---------------------------------------------------------------- small actions used by the loop
    auto curCartRef = [&]() -> Cart& { return stash[bag[curCart]]; };
    auto showToast = [&](const char* s, float secs) { toast = s; toastTimer = secs; };
    auto notify = [&](const std::string& s) {
        notifs.push_back(Notif{ s, 5.5f });
        if (notifs.size() > 4) notifs.erase(notifs.begin());
        play(S_NOTIFY, 0.55f, 1.0f);
    };
    auto startCough = [&](int n) { coughQueue += n; };
    auto applyStyle = [&](const Style& s, float dose) {       // the product you just smoked shapes how you feel
        const float w = Clamp(dose * 2.2f + 0.15f, 0.0f, 1.0f);
        curStyle = MixStyle(curStyle, s, w);
        sub[SUB_WEED].tau   = Lerp(sub[SUB_WEED].tau, s.onset, 0.6f);
        sub[SUB_WEED].decay = Lerp(sub[SUB_WEED].decay, 1.0f / s.decayDiv, 0.6f);
    };
    auto showBanner = [&]() {
        if (equipped == SLOT_CART) {
            const Cart& c = curCartRef();
            banner = CartTitle(c); bannerCol = TypeColor(kStrains[c.sA].type); bannerT = 4.5f;
        } else if (equipped == SLOT_JOINT && jointCount > 0) {
            const Joint& j = joints[curJoint];
            banner = std::string("Joint: ") + kStrains[j.strain].name + "  (" + kStrains[j.strain].type + ")  -  " + (j.q > 0.65f ? "tight roll" : (j.q < 0.35f ? "sloppy roll" : "decent roll"));
            bannerCol = TypeColor(kStrains[j.strain].type); bannerT = 4.5f;
        }
    };
    auto equipSlot = [&](int slot) {
        if (inhaling || lightingT > 0.0f || screwing) return;
        if (slot == SLOT_JOINT && jointCount == 0) { showToast("No joints yet - roll one at the table", 2.4f); return; }
        if (slot == equipped) {                                       // press again = next cart / next joint
            if (slot == SLOT_CART)  { curCart = (curCart + 1) % 3; equipAmt = 0.0f; screwAmt = 0.0f; }
            if (slot == SLOT_JOINT) { curJoint = (curJoint + 1) % jointCount; equipAmt = 0.0f; }
        } else equipped = slot;
        inspecting = false; screwAmt = 0.0f;
        showBanner();
    };

    Vector3 mouthNow{0, 1.5f, 0};

    // =============================================================================================
    //  LOOP
    // =============================================================================================
    while (!WindowShouldClose() && !quit) {
        const float dt = fminf(GetFrameTime(), 0.05f);
        const float t  = (float)GetTime();

        if (GetScreenWidth() != rtW || GetScreenHeight() != rtH) {
            UnloadRenderTexture(scene); UnloadRenderTexture(accum); UnloadRenderTexture(prev);
            rtW = GetScreenWidth(); rtH = GetScreenHeight();
            MakeTargets(sceneRT, 1, rtW, rtH);
            MakeTargets(accumRT, 2, rtW, rtH);
            scene = sceneRT[0]; accum = accumRT[0]; prev = accumRT[1];
        }
        const float sw = (float)rtW, sh = (float)rtH;

        if (IsKeyPressed(KEY_ESCAPE)) {
            if (stashOpen) { stashOpen = false; DisableCursor(); skipMouse = 3; }
            else if (rolling) { rolling = false; showToast("Stopped rolling", 1.6f); }
            else { paused = !paused; if (paused) EnableCursor(); else { DisableCursor(); skipMouse = 3; } }
        }
        if (paused) {
            if (IsKeyPressed(KEY_Q)) quit = true;
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { paused = false; DisableCursor(); skipMouse = 3; }
        }
        if (IsKeyPressed(KEY_F1)) showHelp = !showHelp;

        const Vector3 fwdFlat{ sinf(yaw), 0.0f, cosf(yaw) };
        const Vector3 rightV { -cosf(yaw), 0.0f, sinf(yaw) };
        std::string prompt;
        glows.clear();
        og.time = t;

        // =========================================================================================
        //  UPDATE
        // =========================================================================================
        if (!paused) {
            for (Substance& s : sub) {
                s.target = fmaxf(0.0f, s.target - s.decay * dt);
                s.level += (s.target - s.level) * (1.0f - expf(-dt / s.tau));
            }
            rush = fmaxf(0.0f, rush - dt / 2.6f);
            coughFx = fmaxf(0.0f, coughFx - dt * 2.6f);
            hazeLevel = fmaxf(0.0f, hazeLevel - dt / 420.0f);                                // smoke LINGERS: ~7 minutes to clear
            if (IsKeyPressed(KEY_R)) { for (Substance& s : sub) { s.target = 0; s.level = 0; } rush = 0; hazeLevel = 0; coughQueue = 0; }

            // ---- hotbox: breathe the room and you get a contact high and a cough
            const float contact = Smooth01((hazeLevel - 0.40f) / 0.45f);
            if (contact > 0.02f) {
                Substance& w = sub[SUB_WEED]; const float tgt = contact * 0.55f;
                if (w.target < tgt) w.target += (tgt - w.target) * dt * 0.05f;
            }
            if (contact > 0.10f && !contactNotified) { contactNotified = true; notify("Contact high - the room's smoke is getting to you"); }
            if (hazeLevel > 0.60f && !hotboxNotified) { hotboxNotified = true; notify("Hotboxed! The whole room is full of smoke"); }
            if (hazeLevel < 0.15f) { contactNotified = false; hotboxNotified = false; }
            nextCough -= dt * contact * 1.3f;
            if (nextCough <= 0.0f) { nextCough = RandRange(8.0f, 16.0f); if (contact > 0.25f) startCough(2); }

            const float weed = sub[SUB_WEED].level, booze = sub[SUB_BOOZE].level, nic = sub[SUB_NIC].level;

            const Vector3 eye{ pos.x, groundNow + 1.68f, pos.z };
            const Vector3 fwd{ cosf(pitch) * sinf(yaw), sinf(pitch), cosf(pitch) * cosf(yaw) };
            const Vector3 rightF = Vector3Normalize(Vector3CrossProduct(fwd, Vector3{0, 1, 0}));
            const Vector3 mouth = Vector3Add(Vector3Add(eye, Vector3Scale(fwd, 0.30f)), Vector3{0.0f, -0.09f, 0.0f});
            const Vector3 inheritV{ vel.x * 0.6f, 0.0f, vel.z * 0.6f };
            mouthNow = Vector3Add(eye, Vector3Scale(fwd, 0.12f));

            toastTimer = fmaxf(0.0f, toastTimer - dt);
            bannerT = fmaxf(0.0f, bannerT - dt);
            for (Notif& n : notifs) n.t -= dt;
            notifs.erase(std::remove_if(notifs.begin(), notifs.end(), [](const Notif& n) { return n.t <= 0.0f; }), notifs.end());

            if (stashOpen) {
                if (IsKeyPressed(KEY_E)) { stashOpen = false; DisableCursor(); skipMouse = 3; }
            } else if (rolling) {
                // ================================= ROLLING A JOINT (at the table) =================================
                const bool lmb = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
                const Vector2 md = GetMouseDelta();
                if (skipMouse > 0) skipMouse--;
                if (rollStage == 1) {                                                      // 1: sprinkle flower on the paper
                    const float maxFill = fminf(1.0f, (jarGrams - 0.25f) / 0.65f);
                    if (lmb && rollFill < maxFill) rollFill = fminf(maxFill, rollFill + 0.30f * dt);
                    if (rollWasDown && !lmb && rollFill > 0.08f) {
                        scoreFill = Clamp(1.0f - fabsf(rollFill - 0.62f) / 0.62f, 0.0f, 1.0f);
                        jarGrams = fmaxf(0.0f, jarGrams - (0.25f + 0.65f * rollFill));
                        rollStage = 2; rollProg = 0.0f; rollEven = 0.0f; rollTime = 0.0f;
                        play(S_PAPER, 0.7f, 1.0f);
                    }
                } else if (rollStage == 2) {                                               // 2: roll it - sweep the mouse side to side, steadily
                    if (lmb) {
                        const float speed = fabsf(md.x) / fmaxf(dt, 0.001f);
                        rollProg += fabsf(md.x) * 0.0011f;
                        rollTime += dt;
                        if (speed > 250.0f && speed < 1500.0f) rollEven += dt;
                        if (GetRandomValue(0, 100) < 6) play(S_PAPER, 0.25f, RandRange(0.9f, 1.2f));
                    }
                    if (rollProg >= 1.0f) { scoreRoll = Clamp(rollEven / fmaxf(rollTime, 0.5f), 0.0f, 1.0f); rollStage = 3; sealPos = 0.0f; sealDir = 1.0f; }
                } else if (rollStage == 3) {                                               // 3: lick + seal - click when the marker is in the green
                    sealPos += sealDir * dt * 1.5f;
                    if (sealPos > 1.0f) { sealPos = 1.0f; sealDir = -1.0f; }
                    if (sealPos < 0.0f) { sealPos = 0.0f; sealDir = 1.0f; }
                    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                        const float d = fabsf(sealPos - 0.5f);
                        scoreSeal = d < 0.10f ? 1.0f : (d < 0.25f ? 0.6f : 0.25f);
                        rollStage = 4; play(S_PAPER, 0.5f, 0.8f);
                    }
                } else if (rollStage == 4) {                                               // 4: twist the end
                    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                        if (jointCount < 3) {
                            Joint j; j.life = Lerp(0.55f, 1.0f, scoreFill); j.lit = false; j.strain = jarStrain;
                            j.q = Clamp(0.45f * scoreFill + 0.35f * scoreRoll + 0.20f * scoreSeal, 0.05f, 1.0f);
                            joints[jointCount++] = j;
                            notify(std::string("Rolled a ") + (j.q > 0.65f ? "tight, fat" : (j.q < 0.35f ? "sloppy" : "decent")) + " " + kStrains[jarStrain].name + " joint");
                        } else showToast("You're carrying enough joints already", 2.2f);
                        rolling = false;
                    }
                }
                rollWasDown = lmb;
            } else {
            // ========================================= PLAYING =========================================
            // ---- mouse look (floaty when high, snappy when buzzed)
            Vector2 md = GetMouseDelta();
            if (skipMouse > 0) { skipMouse--; md = Vector2{0, 0}; }
            float lookRate = 90.0f;
            lookRate = Lerp(lookRate, 7.0f, weed * (1.0f - 0.4f * curStyle.energy));
            lookRate = Lerp(lookRate, 10.0f, booze);
            lookRate = Lerp(lookRate, 160.0f, nic);
            const float la = 1.0f - expf(-dt * lookRate);
            lookSmooth.x += (md.x - lookSmooth.x) * la;
            lookSmooth.y += (md.y - lookSmooth.y) * la;
            yaw   -= lookSmooth.x * 0.0022f;
            pitch -= lookSmooth.y * 0.0022f;
            pitch = Clamp(pitch, -1.5f, 1.5f);

            // ---- movement (the strain sets how fast / slow you feel)
            Vector3 wish{0, 0, 0};
            if (IsKeyDown(KEY_W)) wish = Vector3Add(wish, fwdFlat);
            if (IsKeyDown(KEY_S)) wish = Vector3Subtract(wish, fwdFlat);
            if (IsKeyDown(KEY_D)) wish = Vector3Add(wish, rightV);
            if (IsKeyDown(KEY_A)) wish = Vector3Subtract(wish, rightV);
            const bool moving = Vector3LengthSqr(wish) > 0.0001f;
            if (moving) wish = Vector3Normalize(wish);

            float speed = IsKeyDown(KEY_LEFT_SHIFT) ? 3.6f : 2.2f;
            speed *= Lerp(1.0f, curStyle.speed, Clamp(weed * 1.5f, 0.0f, 1.0f)) * (1.0f - 0.12f * booze + 0.18f * nic);
            Vector3 desired = Vector3Scale(wish, speed);
            const float stumble = booze * (1.1f * sinf(t * 0.9f) + 0.6f * sinf(t * 2.3f)) * (moving ? 0.5f : 0.2f);
            desired = Vector3Add(desired, Vector3Scale(rightV, stumble));

            float k = 14.0f;
            k = Lerp(k, Lerp(2.6f, 6.0f, curStyle.energy), weed);
            k = Lerp(k, 5.0f, booze);
            k = Lerp(k, 20.0f, nic);
            const float va = 1.0f - expf(-k * dt);
            vel.x += (desired.x - vel.x) * va;
            vel.z += (desired.z - vel.z) * va;
            pos.x += vel.x * dt;
            pos.z += vel.z * dt;

            // ---- room: walls, headboard, the table; the mattress is 0.51 m high and you can stand on it
            pos.x = Clamp(pos.x, -1.55f, 1.55f);
            pos.z = Clamp(pos.z, -1.40f, 3.50f);
            {   // table (box + player radius)
                const float r = 0.25f, x0 = kTablePos.x - 0.45f - r, x1 = kTablePos.x + 0.45f + r, z0 = kTablePos.z - 0.275f - r, z1 = kTablePos.z + 0.275f + r;
                if (pos.x > x0 && pos.x < x1 && pos.z > z0 && pos.z < z1) {
                    const float dl = pos.x - x0, dr = x1 - pos.x, df = pos.z - z0, db = z1 - pos.z;
                    const float m = fminf(fminf(dl, dr), fminf(df, db));
                    if (m == dl) pos.x = x0; else if (m == dr) pos.x = x1; else if (m == df) pos.z = z0; else pos.z = z1;
                }
            }
            const bool onBed = pos.x > -1.70f && pos.x < 1.62f && pos.z > -1.45f && pos.z < 1.72f;
            groundNow += ((onBed ? 0.51f : 0.0f) - groundNow) * (1.0f - expf(-dt * 9.0f));

            const float spd = sqrtf(vel.x * vel.x + vel.z * vel.z);
            speedNorm = Clamp(spd / 3.0f, 0.0f, 1.2f);
            walkPhase += spd * dt * 2.4f;

            // ---- interactions: the table (roll) / the stash
            {
                const bool nearTable = Vector2Distance(Vector2{pos.x, pos.z}, Vector2{kTablePos.x, kTablePos.z}) < 1.7f
                                       && LookDot(eye, fwd, Vector3{kTablePos.x, 0.55f, kTablePos.z}) > 0.80f;
                const bool nearStash = Vector2Distance(Vector2{pos.x, pos.z}, Vector2{stashPoint.x, stashPoint.z}) < 1.7f
                                       && LookDot(eye, fwd, stashPoint) > 0.80f;
                if (nearTable) {
                    if (jarGrams < 0.30f) {
                        prompt = "[E]  Replace the empty jar";
                        if (IsKeyPressed(KEY_E)) { jarGrams = 3.5f; notify(std::string("New jar: ") + kStrains[jarStrain].name + " (3.5 g)"); }
                    } else {
                        prompt = std::string(TextFormat("[E]  Roll a joint   (%.1f g of ", jarGrams)) + kStrains[jarStrain].name + " left)";
                        if (IsKeyPressed(KEY_E) && equipped < 0) {
                            rolling = true; rollStage = 1; rollFill = 0.0f; rollWasDown = false; skipMouse = 2;
                        } else if (IsKeyPressed(KEY_E)) showToast("Holster what you're holding first (Q)", 2.0f);
                    }
                } else if (nearStash) {
                    prompt = "[E]  Open the stash";
                    if (IsKeyPressed(KEY_E)) { stashOpen = true; EnableCursor(); }
                }
            }

            // ---- equip / holster / tricks / inspect / screw / chamber
            if (IsKeyPressed(KEY_ONE))   equipSlot(SLOT_CART);
            if (IsKeyPressed(KEY_TWO))   equipSlot(SLOT_WHISKEY);
            if (IsKeyPressed(KEY_THREE)) equipSlot(SLOT_NIC);
            if (IsKeyPressed(KEY_FOUR))  equipSlot(SLOT_JOINT);
            if (IsKeyPressed(KEY_FIVE))  equipSlot(SLOT_LIGHTER);
            if (IsKeyPressed(KEY_Q) && !inhaling && lightingT <= 0.0f && !screwing) { equipped = -1; inspecting = false; }
            if (IsKeyPressed(KEY_T)) {
                trick = (trick + 1) % 4;
                const char* names[4] = { "Trick: none", "Trick: smoke rings", "Trick: ghost inhale", "Trick: dragon (nose)" };
                showToast(names[trick], 1.8f);
            }
            if (IsKeyPressed(KEY_C) && equipped == SLOT_CART && curCartRef().sB >= 0) {
                Cart& c = curCartRef(); c.chamber = 1 - c.chamber;
                showToast(TextFormat("Chamber: %s", kStrains[c.chamber == 0 ? c.sA : c.sB].name), 2.0f);
            }
            if (IsKeyPressed(KEY_F) && equipped == SLOT_CART && curCartRef().design == D_PEN && !curCartRef().attached && !screwing) {
                screwing = true; screwAmt = 0.0f; play(S_SCREW, 0.8f, 1.0f);
            }
            if (screwing) {
                screwAmt += dt / 1.3f;
                if (screwAmt >= 1.0f) { screwAmt = 1.0f; screwing = false; curCartRef().attached = true; showToast("Screwed on - ready", 1.8f); }
            }
            if (IsKeyPressed(KEY_M)) {
                if (equipped == SLOT_CART && !inhaling && !screwing && curCartRef().attached) { inspecting = !inspecting; inspectT = 0.0f; }
                else if (equipped == SLOT_NIC && !inhaling) { inspecting = !inspecting; inspectT = 0.0f; }
                else showToast("Equip a cart (screwed on) or the slushie to inspect it", 2.2f);
            }
            if (inspecting && ((equipped != SLOT_CART && equipped != SLOT_NIC) || IsMouseButtonPressed(MOUSE_BUTTON_LEFT))) inspecting = false;

            if (equipped != lastEquipped) { equipAmt = 0.0f; lastEquipped = equipped; useAmt = 0.0f; holdTime = 0.0f; xAmt = 0.0f; lightingT = 0.0f; inhaling = false; stopSfx(S_INHALE); }
            equipAmt = fminf(1.0f, equipAmt + dt * 3.5f);

            // ---- the item state machine
            cooldown = fmaxf(0.0f, cooldown - dt);
            blinkT   = fmaxf(0.0f, blinkT - dt);
            flameOn  = false;
            const bool lmb = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
            const bool canAct = equipped >= 0 && equipAmt >= 1.0f && !inspecting && !screwing;
            if (equipped >= 0) {
                Item& it = items[equipped];
                if (equipped == SLOT_LIGHTER) {
                    flameOn = canAct && lmb && lighterFuel > 0.0f;
                    if (canAct && lmb && lighterFuel <= 0.0f && cooldown <= 0.0f) { showToast("Lighter's out of fluid - restock at the dresser", 2.4f); cooldown = 1.5f; }
                    if (flameOn) lighterFuel = fmaxf(0.0f, lighterFuel - 0.018f * dt);       // ~55 s of flame
                    useAmt = flameOn ? fminf(1.0f, useAmt + dt / it.raiseTime) : fmaxf(0.0f, useAmt - dt / 0.25f);
                } else if (lightingT > 0.0f) {                                                // lighting the joint
                    lightingT -= dt;
                    useAmt = fminf(1.0f, useAmt + dt / it.raiseTime);
                    if (lightingT < 0.9f && !joints[curJoint].lit) { joints[curJoint].lit = true; play(S_FLAME, 0.5f, 1.0f); }
                    if (lightingT <= 0.0f) { lightingT = 0.0f; cooldown = 0.5f; }
                } else {
                    if (!inhaling && canAct && cooldown <= 0.0f && lmb) {
                        bool refuse = false;
                        if (equipped == SLOT_CART) {
                            Cart& c = curCartRef();
                            if (!c.attached) { refuse = true; showToast("Screw it onto your battery first  [F]", 2.4f); }
                            else if (c.oil[0] + c.oil[1] <= 0.02f) { refuse = true; blinkT = 1.2f; play(S_BLINK, 0.6f, 1.0f); showToast("Cart is empty - swap it in the stash (3 blinks = dead)", 2.8f); }
                        } else if (equipped == SLOT_JOINT) {
                            Joint& j = joints[curJoint];
                            if (j.life <= 0.02f) { refuse = true; showToast("That joint is finished", 2.2f); }
                            else if (!j.lit) {
                                refuse = true;
                                if (lighterFuel <= 0.0f) showToast("Lighter's out of fluid - restock at the dresser", 2.4f);
                                else { lightingT = 1.7f; lighterFuel = fmaxf(0.0f, lighterFuel - 0.03f); play(S_FLICK, 0.8f, 1.0f); }
                            }
                        } else if (equipped == SLOT_WHISKEY && whiskeyVol <= 0.01f) {
                            refuse = true; showToast("The bottle's empty - grab a new one from the stash", 2.6f);
                        } else if (equipped == SLOT_NIC && nicPuffs <= 0.0f) {
                            refuse = true; blinkT = 1.2f; showToast("Out of puffs - grab a new slushie from the stash", 2.6f);
                        }
                        if (refuse) cooldown = 0.8f;
                        else { inhaling = true; play(S_INHALE, 0.7f, equipped == SLOT_NIC ? 1.15f : (equipped == SLOT_JOINT ? 0.92f : 1.0f)); }
                    }
                    if (inhaling) {
                        useAmt = fminf(1.0f, useAmt + dt / it.raiseTime);
                        if (useAmt >= 1.0f) holdTime += dt;
                        const bool blinkerHit = (equipped == SLOT_CART && holdTime >= 5.0f);           // held it so long the battery cuts out
                        if (!lmb || holdTime >= it.maxHold || blinkerHit) {                            // release = finish the pull
                            stopSfx(S_INHALE);
                            if (useAmt > 0.85f) {
                                const float full = Clamp(holdTime / (equipped == SLOT_CART ? 5.0f : it.maxHold), 0.0f, 1.0f);
                                float dose = it.dose * (0.6f + 0.4f * full) * (blinkerHit ? 1.35f : 1.0f);
                                Style hitStyle = curStyle; bool weedHit = false; float coughChance = 0.0f; int coughN = 3;
                                if (equipped == SLOT_CART) {                                            // quality: thick/slow oil lasts + hits, thin/fast drains + is weak
                                    Cart& c = curCartRef();
                                    int ch = (c.sB >= 0) ? c.chamber : 0;
                                    if (c.sB >= 0 && c.oil[ch] <= 0.02f) ch = 1 - ch;
                                    const float used = Lerp(0.085f, 0.028f, c.q) * (0.6f + 0.4f * full) * (blinkerHit ? 1.8f : 1.0f);
                                    dose *= fminf(1.0f, c.oil[ch] / used) * Lerp(0.55f, 1.15f, c.q);
                                    c.oil[ch] = fmaxf(0.0f, c.oil[ch] - used);
                                    const int sIdx = (ch == 0) ? c.sA : c.sB;
                                    hitStyle = kStrains[sIdx].st; weedHit = true;
                                    coughChance = hitStyle.harsh * 0.6f + (1.0f - c.q) * 0.22f + (blinkerHit ? 0.0f : 0.0f);
                                    if (!c.tasted) {
                                        c.tasted = true;
                                        showToast(c.q > 0.65f ? "Smooth. Thick, flavourful pull." : (c.q < 0.35f ? "Harsh and weak... that's boof." : "Decent. Nothing special."), 2.6f);
                                    }
                                    if (c.oil[0] + c.oil[1] <= 0.02f) { c.oil[0] = c.oil[1] = 0.0f; showToast("That's the last of it - cart is dry", 2.8f); }
                                    cartHits.push_back(t);
                                    cartHits.erase(std::remove_if(cartHits.begin(), cartHits.end(), [&](float h) { return t - h > 120.0f; }), cartHits.end());
                                    if (cartHits.size() >= 5) { startCough(3); cartHits.clear(); showToast("5 rips in a row - you start coughing", 2.4f); }
                                } else if (equipped == SLOT_JOINT) {                                    // flower: smoother, nicer, longer
                                    Joint& j = joints[curJoint];
                                    const float used = 0.030f * (0.6f + 0.4f * full);
                                    dose *= fminf(1.0f, j.life / used) * Lerp(0.85f, 1.2f, j.q);
                                    j.life = fmaxf(0.0f, j.life - used);
                                    hitStyle = JointStyle(kStrains[j.strain].st, j.q); weedHit = true;
                                    coughChance = 0.10f + 0.45f * full + hitStyle.harsh; coughN = 2;
                                    jointHits.push_back(t);
                                    jointHits.erase(std::remove_if(jointHits.begin(), jointHits.end(), [&](float h) { return t - h > 90.0f; }), jointHits.end());
                                    if (jointHits.size() >= 4) { coughChance = 1.0f; jointHits.clear(); }
                                    if (j.life <= 0.0f) { j.life = 0.0f; j.lit = false; }
                                } else if (equipped == SLOT_WHISKEY) {
                                    const float used = 0.10f * (0.6f + 0.4f * full);
                                    dose *= fminf(1.0f, whiskeyVol / used);
                                    whiskeyVol = fmaxf(0.0f, whiskeyVol - used);
                                    play(S_GULP, 0.8f, 1.0f);
                                    if (whiskeyVol <= 0.01f) { whiskeyVol = 0.0f; showToast("The bottle's empty", 2.8f); }
                                } else if (equipped == SLOT_NIC) {
                                    nicPuffs = fmaxf(0.0f, nicPuffs - 200.0f * (0.6f + 0.4f * full));
                                    coughChance = 0.06f * full;
                                    if (nicPuffs <= 0.0f) showToast("Slushie is out of puffs", 2.6f);
                                }
                                if (weedHit) applyStyle(hitStyle, dose);
                                if (it.sub >= 0) sub[it.sub].target = fminf(1.0f, sub[it.sub].target + dose);
                                if (equipped == SLOT_NIC) rush = 1.0f;
                                tokes++;

                                if (blinkerHit) {                                                       // BLINKER: battery cut out
                                    blinkers++; blinkT = 1.6f; play(S_BLINK, 0.7f, 1.0f);
                                    notify(std::string(Ordinal(blinkers)) + " Blinker finished");
                                    startCough(4);
                                } else if (coughChance > 0.0f && Rand01() < coughChance) startCough(coughN);

                                if (it.puffSize > 0.0f) {                                               // exhale: small, thin, then it lingers
                                    exhaleTint = it.puffTint; exhaleRate = it.rate; exhaleHaze = it.hazeAdd; exhaleLife0 = it.life0; exhaleLife1 = it.life1;
                                    play(S_EXHALE, 0.45f + 0.25f * full, equipped == SLOT_NIC ? 1.2f : 1.0f);
                                    if (trick == 1)      { ringsLeft = 4; ringTimer = 0.12f; exhaleTimer = exhaleTotal = 0.35f; exhaleSize = it.puffSize * 0.4f; }
                                    else if (trick == 2) { for (int i = 0; i < 18; i++) EmitGhost(puffs, Vector3Add(mouth, Vector3Scale(fwd, -0.02f)), fwd, it.puffTint); exhaleTimer = exhaleTotal = 0.25f; exhaleSize = it.puffSize * 0.3f; }
                                    else if (trick == 3) { dragonT = 1.1f; exhaleTimer = exhaleTotal = 0.2f; exhaleSize = it.puffSize * 0.3f; }
                                    else                 { exhaleTimer = exhaleTotal = it.exhale * (0.6f + 0.4f * full); exhaleSize = it.puffSize * (0.7f + 0.5f * full); }
                                    if (trick > 0 && !seenTrick[trick]) { seenTrick[trick] = true; notify(trick == 1 ? "Trick landed: smoke rings" : (trick == 2 ? "Trick landed: ghost inhale" : "Trick landed: dragon")); }
                                }
                                cooldown = 1.1f;
                            }
                            inhaling = false; holdTime = 0.0f;
                        }
                    } else {
                        useAmt = fmaxf(0.0f, useAmt - dt / 0.35f);
                    }
                }
            } else { inhaling = false; useAmt = 0.0f; holdTime = 0.0f; }

            // ---- lighter flame / joint crackle sounds
            if (flameOn && !wasFlame) play(S_FLICK, 0.8f, 1.0f);
            if (flameOn && !playing(S_FLAME)) play(S_FLAME, 0.4f, 1.0f);
            if (!flameOn && wasFlame && lightingT <= 0.0f) stopSfx(S_FLAME);
            wasFlame = flameOn;
            if (lightingT <= 0.0f && !flameOn && playing(S_FLAME)) stopSfx(S_FLAME);
            if (equipped == SLOT_JOINT && jointCount > 0 && joints[curJoint].lit && !playing(S_CRACKLE)) play(S_CRACKLE, 0.28f + 0.3f * (inhaling ? 1.0f : 0.0f), 1.0f);

            // ---- a lit joint burns down by itself while it's in your hand (a good roll burns slow and even)
            if (equipped == SLOT_JOINT && jointCount > 0) {
                Joint& j = joints[curJoint];
                if (j.lit && j.life > 0.0f) {
                    j.life -= dt / 330.0f * Lerp(1.5f, 0.85f, j.q);
                    if (j.life <= 0.0f) {
                        j.life = 0.0f; j.lit = false; notify("That joint's done");
                        for (int i = curJoint; i < jointCount - 1; i++) joints[i] = joints[i + 1];      // roach goes in the ashtray
                        jointCount--; if (curJoint >= jointCount) curJoint = 0;
                        if (jointCount == 0) equipped = -1;
                    }
                }
            }

            // ---- X pose (inspect / lighting) + oil inspect tilt
            float xTarget = 0.0f;
            if ((equipped == SLOT_CART || equipped == SLOT_NIC) && inspecting) xTarget = 1.0f;
            if (equipped == SLOT_JOINT && lightingT > 0.0f) xTarget = 1.0f;
            xAmt += (xTarget - xAmt) * (1.0f - expf(-dt * 5.0f));
            if (inspecting) inspectT += dt;
            inspectTilt = (equipped == SLOT_CART) ? xAmt * 0.60f * sinf(t * 1.1f) : 0.0f;

            // ---- LED at the bottom: flashes while you inhale, blinks 3x when dead / cut out
            float ledTarget = ((equipped == SLOT_CART || equipped == SLOT_NIC) && inhaling) ? 1.0f : 0.0f;
            if (blinkT > 0.0f) ledTarget = (fmodf(blinkT * 5.0f, 1.0f) > 0.5f) ? 1.0f : 0.0f;
            ledLevel += (ledTarget - ledLevel) * (1.0f - expf(-dt * (ledTarget > ledLevel ? 30.0f : 9.0f)));

            // ---- coughing fits
            if (coughQueue > 0) {
                coughTick -= dt;
                if (coughTick <= 0.0f) {
                    coughQueue--; coughTick = 0.36f; coughFx = 1.0f;
                    play(S_COUGH1 + GetRandomValue(0, 2), 0.9f, RandRange(0.92f, 1.08f));
                    float junk = 0.0f;
                    for (int i = 0; i < 7; i++) EmitSmoke(puffs, mouth, fwd, rightF, 1.0f, 0.4f, Color{225, 232, 228, 255}, inheritV, junk, 0.0f, 3.0f, 6.0f);
                }
            }

            // ---- your exhale: small thin cloud (rate per item) + tricks
            if (exhaleTimer > 0.0f) {
                exhaleTimer -= dt;
                const float kk = Clamp(exhaleTimer / fmaxf(exhaleTotal, 0.01f), 0.0f, 1.0f);
                const float rate = exhaleRate * (0.35f + 0.65f * kk) * (0.5f + exhaleSize);
                int n = (int)(rate * dt);
                if (Rand01() < rate * dt - (float)n) n++;
                for (int i = 0; i < n; i++) EmitSmoke(puffs, mouth, fwd, rightF, kk, exhaleSize, exhaleTint, inheritV, hazeLevel, exhaleHaze, exhaleLife0, exhaleLife1);
            }
            if (ringsLeft > 0) {
                ringTimer -= dt;
                if (ringTimer <= 0.0f) { EmitRing(puffs, mouth, fwd, exhaleTint, inheritV); ringsLeft--; ringTimer = 0.30f; hazeLevel = fminf(1.0f, hazeLevel + 0.002f); }
            }
            if (dragonT > 0.0f) {                                                                       // dragon: two streams out of the nose
                dragonT -= dt;
                const Vector3 down = Vector3Normalize(Vector3Add(fwd, Vector3{0.0f, -0.55f, 0.0f}));
                for (int s = -1; s <= 1; s += 2) {
                    const Vector3 nose = Vector3Add(Vector3Add(eye, Vector3Scale(fwd, 0.26f)), Vector3Add(Vector3Scale(rightF, 0.018f * (float)s), Vector3{0.0f, -0.035f, 0.0f}));
                    if (GetRandomValue(0, 100) < 70) EmitSmoke(puffs, nose, down, rightF, 0.8f, 0.4f, exhaleTint, inheritV, hazeLevel, 0.0004f, exhaleLife0, exhaleLife1);
                }
            }
            } // ---- end PLAYING

            // ---- smoke: ambient hotbox puffs that pool in the room, physics for everything
            {
                int ambientCount = 0;
                for (const Puff& p : puffs) if (p.tag == 1) ambientCount++;
                const int wanted = (int)(hazeLevel * 180.0f);
                ambientAcc += dt * 5.0f;
                while (ambientAcc >= 1.0f) { ambientAcc -= 1.0f; if (ambientCount < wanted) { SpawnAmbient(puffs); ambientCount++; } }
            }
            for (Puff& p : puffs) {
                p.age += dt;
                p.vel = Vector3Scale(p.vel, expf(-p.drag * dt));
                if (p.tag == 2) {                                                                       // ghost: hover, then get sucked back in
                    if (p.age > p.aux) {
                        const Vector3 dd = Vector3Subtract(mouthNow, p.pos);
                        p.vel = Vector3Add(p.vel, Vector3Scale(dd, 10.0f * dt));
                        if (Vector3Length(dd) < 0.12f) p.age = p.life;
                    }
                } else if (p.tex != 3) {
                    const float k2 = (p.tag == 1) ? 0.5f : 1.0f;
                    if (p.tag == 0) p.vel.y += 0.09f * dt;                                              // warm breath rises
                    p.vel.x += sinf(p.pos.y * 2.7f + p.age * 1.3f + p.seed) * 0.22f * dt * k2;           // slow turbulence = curling
                    p.vel.z += cosf(p.pos.x * 2.3f + p.age * 1.1f + p.seed * 1.7f) * 0.22f * dt * k2;
                    p.vel.y += sinf(p.pos.z * 2.9f + p.age * 0.9f + p.seed * 2.3f) * 0.06f * dt * k2;
                }
                p.pos = Vector3Add(p.pos, Vector3Scale(p.vel, dt));
                p.rot += p.rotVel * dt;
            }
            puffs.erase(std::remove_if(puffs.begin(), puffs.end(), [](const Puff& p) { return p.age >= p.life; }), puffs.end());
            if (puffs.size() > 700) puffs.erase(puffs.begin(), puffs.begin() + (long)(puffs.size() - 700));
        }

        // ---- music: the weed brings it in. sativa / energetic strains = fast "geeked" track, indica = slow hazy one
        if (audioOk) {
            if (musChill.frameCount > 0) UpdateMusicStream(musChill);
            if (musGeek.frameCount > 0)  UpdateMusicStream(musGeek);
            const float wl = sub[SUB_WEED].level;
            const float geek = Smooth01(curStyle.energy * 1.15f);
            const float base = Smooth01(wl * 1.5f) * 0.55f * (paused ? 0.3f : 1.0f);
            if (musGeek.frameCount > 0)  { SetMusicVolume(musGeek, base * geek);          SetMusicPitch(musGeek, Lerp(1.0f, 0.96f, wl * 0.5f)); }
            if (musChill.frameCount > 0) { SetMusicVolume(musChill, base * (1.0f - geek)); SetMusicPitch(musChill, Lerp(1.0f, 0.92f, curStyle.sleepy * wl)); }
        }

        // =========================================================================================
        //  CAMERA  (the feels bend it too)
        // =========================================================================================
        const float weed = sub[SUB_WEED].level, booze = sub[SUB_BOOZE].level, nic = sub[SUB_NIC].level;
        const float rushE = Smooth01(rush);

        const float bobY = sinf(walkPhase * 2.0f) * 0.028f * speedNorm;
        const float bobX = cosf(walkPhase) * 0.014f * speedNorm;

        const float yawWob   = booze * 0.035f * sinf(t * 0.7f) + weed * 0.015f * sinf(t * 0.4f);
        const float pitchWob = weed * 0.020f * sinf(t * 0.55f) + booze * 0.020f * sinf(t * 1.1f) + rushE * 0.004f * sinf(t * 80.0f) - coughFx * 0.07f;
        const float roll     = booze * DEG2RAD * (7.0f * sinf(t * 0.9f) + 3.0f * sinf(t * 2.1f)) + weed * DEG2RAD * (2.0f + 3.0f * curStyle.sleepy) * sinf(t * 0.5f)
                             + coughFx * DEG2RAD * 3.0f * sinf(t * 40.0f);
        const float fov      = 72.0f + weed * (5.0f * sinf(t * 0.6f) + curStyle.energy * 4.0f * sinf(t * 2.3f)) + booze * (3.0f + 4.0f * sinf(t * 0.4f)) - rushE * 9.0f - coughFx * 5.0f;

        const float cyaw = yaw + yawWob, cpitch = Clamp(pitch + pitchWob, -1.5f, 1.5f);
        Camera3D cam{};
        const Vector3 fwdCam{ cosf(cpitch) * sinf(cyaw), sinf(cpitch), cosf(cpitch) * cosf(cyaw) };
        const Vector3 rightCam = Vector3Normalize(Vector3CrossProduct(fwdCam, Vector3{0, 1, 0}));
        cam.position   = Vector3{ pos.x + rightCam.x * bobX, groundNow + 1.68f + bobY, pos.z + rightCam.z * bobX };
        cam.target     = Vector3Add(cam.position, fwdCam);
        cam.up         = Vector3RotateByAxisAngle(Vector3{0, 1, 0}, fwdCam, roll);
        cam.fovy       = fov;
        cam.projection = CAMERA_PERSPECTIVE;

        {
            const float vp[3] = { cam.position.x, cam.position.y, cam.position.z };
            SetShaderValue(lit, locViewPos, vp, SHADER_UNIFORM_VEC3);
            og.view = cam.position;
        }

        // ---- the slushie's screen (drawn before the scene because render-to-texture can't nest)
        if (equipped == SLOT_NIC) {
            const Color blue{90, 175, 255, 255};
            const float batt = Clamp(nicPuffs / 15000.0f, 0.0f, 1.0f);
            BeginTextureMode(screenRT);
                ClearBackground(Color{2, 4, 10, 255});
                DrawRectangleLines(52, 70, 88, 44, blue);
                DrawRectangle(140, 82, 6, 20, blue);
                const int bars = (int)ceilf(batt * 4.0f - 0.001f);
                for (int i = 0; i < 4; i++) DrawRectangle(58 + i * 20, 76, 16, 32, i < bars ? blue : Color{30, 50, 80, 255});
                const char* num = TextFormat("%d", (int)nicPuffs);
                const bool dead = nicPuffs <= 0.0f;
                const Color nc = dead ? (fmodf(t, 1.0f) < 0.5f ? Color{255, 80, 80, 255} : Color{60, 20, 20, 255}) : Color{235, 245, 255, 255};
                DrawText(num, 96 - MeasureText(num, 64) / 2, 250, 64, nc);
                DrawText("PUFFS", 96 - MeasureText("PUFFS", 34) / 2, 330, 34, blue);
                DrawText("LEFT", 96 - MeasureText("LEFT", 28) / 2, 372, 28, Color{70, 130, 200, 255});
                DrawRectangleLines(58, 480, 76, 420, blue);                                         // e-liquid gauge
                DrawRectangle(62, 484 + (int)(412.0f * (1.0f - batt)), 68, (int)(412.0f * batt), Color{60, 150, 255, 255});
                DrawText("E-LIQ", 96 - MeasureText("E-LIQ", 24) / 2, 920, 24, Color{70, 130, 200, 255});
            EndTextureMode();
        }

        const float simDt = paused ? 0.0f : dt;

        // =========================================================================================
        //  RENDER  -  scene -> (trail feedback) -> (warp/grade) -> screen
        // =========================================================================================
        BeginTextureMode(scene);
            ClearBackground(Color{5, 6, 9, 255});
            BeginMode3D(cam);
                rlDisableBackfaceCulling();

                DrawProp(room, MatrixIdentity());
                {
                    const Style& js = kStrains[jarStrain].st;
                    const Color jt{ (unsigned char)Clamp(80.0f * js.tr, 0.0f, 255.0f), (unsigned char)Clamp(140.0f * js.tg, 0.0f, 255.0f), (unsigned char)Clamp(60.0f * js.tb, 0.0f, 255.0f), 255 };
                    DrawTable(gfx, jarGrams / 3.5f, jt);
                }

                // ---- YOUR arms + the item in your hand (one shared pose blend, so hands and items always line up)
                {
                    const int   ki  = (equipped >= 0) ? equipped : 0;
                    const float eqA = (equipped >= 0) ? Smooth01(equipAmt) : 0.0f;
                    const float useA = (equipped >= 0) ? Smooth01(useAmt) : 0.0f;
                    const float xA  = Smooth01(xAmt);
                    const Vector3 off{ cosf(walkPhase) * 0.005f * speedNorm * (1.0f - useA),
                                       sinf(t * 1.6f) * 0.0025f + sinf(walkPhase * 2.0f) * 0.007f * speedNorm * (1.0f - useA), 0.0f };
                    const Vector3 inh{ vel.x * 0.6f, 0.0f, vel.z * 0.6f };

                    if (body.ok) {
                        PoseFPBody(body, KeyHold(ki), KeyUse(ki), KeyX(ki), eqA, useA, xA);
                        Matrix bm = MatrixTranslate(0.0f, -168.0f, -14.0f);          // eyes -> origin (Peter space is cm)
                        bm = MatrixMultiply(bm, MatrixScale(0.01f, 0.01f, 0.01f));
                        bm = MatrixMultiply(bm, MatrixRotateY(PI));                  // Peter looks +Z, the camera looks -Z
                        bm = MatrixMultiply(bm, MatrixTranslate(off.x, off.y, off.z));
                        bm = MatrixMultiply(bm, CamToWorld(cam));
                        for (int m = 0; m < body.model.meshCount; m++)
                            DrawMesh(body.model.meshes[m], body.model.materials[body.model.meshMaterial[m]], bm);
                    }

                    if (equipped >= 0 && !rolling) {
                        const Item& it = items[equipped];
                        const HeldPose hp = BlendHeld(body, KeyHold(ki), KeyUse(ki), KeyX(ki), eqA, useA, xA);
                        const Vector3 c = Vector3Add(hp.c, off);
                        Matrix M = MatrixIdentity();
                        auto addLed = [&](Vector3 at, Color col, float size) {
                            if (ledLevel < 0.02f) return;
                            const float fl = 0.75f + 0.25f * sinf(t * 45.0f);
                            glows.push_back(Glow{ at, size * (0.8f + 0.9f * ledLevel), Fade(col, ledLevel * fl) });
                            glows.push_back(Glow{ at, size * 0.4f * (0.8f + 0.9f * ledLevel), Fade(Color{255, 240, 215, 255}, ledLevel * fl) });
                        };
                        if (equipped == SLOT_CART) {
                            Cart& cs = curCartRef();
                            const float designLen = cs.design == D_PEN ? kPenLen : (cs.design == D_ACE ? kAceLen : kFuegoLen);
                            const float heldLen = cs.design == D_PEN ? 0.16f : 0.12f;
                            const float sc = heldLen / designLen;
                            const float tau = Lerp(0.12f, 2.2f, cs.q);                                  // THICK oil moves slowly, thin oil sloshes fast
                            M = HeldMatrix(MatrixScale(sc, sc, sc), c, hp.a, inspectTilt, cam);
                            Vector3 ledAt;
                            if (cs.design == D_PEN) {
                                DrawPen(gfx, og, M, cartBodies[curCart], cs.oil[0], cs.attached ? 0.0f : 1.0f - Smooth01(screwAmt), cartSim[0], tau, simDt);
                                ledAt = Vector3Transform(Vector3{0.0f, -0.066f, 0.0f}, M);
                            } else if (cs.design == D_ACE) {
                                DrawAce(gfx, og, M, cs.oil[0], cartSim[0], tau, simDt);
                                ledAt = Vector3Transform(Vector3{0.0f, -0.040f, 0.0f}, M);
                            } else {
                                DrawFuego(gfx, og, M, cs.oil, cartSim, tau, simDt);
                                ledAt = Vector3Transform(Vector3{0.0f, -0.044f, 0.0f}, M);
                            }
                            addLed(ledAt, Color{255, 165, 55, 255}, 0.05f);
                        } else if (equipped == SLOT_WHISKEY) {
                            M = HeldMatrix(PlaceMatrix(it.prop, it.heldLen), c, hp.a, 0.0f, cam);
                            DrawWhiskey(it.prop, og, M, whiskeyVol, whiskeySim, simDt);
                        } else if (equipped == SLOT_NIC) {
                            M = HeldMatrix(PlaceMatrix(it.prop, it.heldLen), c, hp.a, 0.0f, cam);
                            DrawProp(it.prop, M);
                            {   // live screen on top of the model's own screen art
                                const Matrix q = MatrixMultiply(MatrixMultiply(MatrixScale(0.0132f, 1.0f, 0.0704f), MatrixRotateX(PI * 0.5f)),
                                                                MatrixTranslate(0.0181f, 0.0398f, 0.0113f));
                                const float one = 1.0f, zero = 0.0f;
                                SetShaderValue(lit, g_locEmitOn, &one, SHADER_UNIFORM_FLOAT);
                                SetShaderValue(lit, g_locFlipV, &one, SHADER_UNIFORM_FLOAT);
                                DrawMesh(screenQuad, screenMat, MatrixMultiply(q, M));
                                SetShaderValue(lit, g_locEmitOn, &zero, SHADER_UNIFORM_FLOAT);
                                SetShaderValue(lit, g_locFlipV, &zero, SHADER_UNIFORM_FLOAT);
                            }
                            const Vector3 bottom = Vector3Transform(Vector3{ it.prop.center.x, it.prop.center.y - 0.5f * it.prop.size.y, it.prop.center.z }, M);
                            const Vector3 middle = Vector3Transform(it.prop.center, M);
                            addLed(bottom, Color{70, 150, 255, 255}, 0.06f);
                            if (ledLevel > 0.02f) glows.push_back(Glow{ middle, 0.10f, Fade(Color{60, 130, 255, 255}, 0.45f * ledLevel) });   // the whole slushie lights up
                        } else if (equipped == SLOT_JOINT && jointCount > 0) {
                            const Joint& j = joints[curJoint];
                            const float h = 0.5f * it.heldLen, s = Lerp(0.2f, 1.0f, Clamp(j.life, 0.0f, 1.0f));
                            Matrix base = PlaceMatrix(it.prop, it.heldLen);
                            base = MatrixMultiply(base, MatrixMultiply(MatrixMultiply(MatrixTranslate(0.0f, -h, 0.0f), MatrixScale(1.0f, s, 1.0f)), MatrixTranslate(0.0f, h, 0.0f)));
                            M = HeldMatrix(base, c, hp.a, 0.0f, cam);
                            DrawProp(it.prop, M);
                            if (j.lit && j.life > 0.0f) {
                                const Vector3 tip = Vector3Transform(Vector3{ it.prop.center.x, it.prop.center.y - 0.5f * it.prop.size.y, it.prop.center.z }, M);
                                const float drag = useA * (inhaling ? 1.0f : 0.0f);
                                const float fl = 0.8f + 0.2f * sinf(t * 23.0f) * sinf(t * 7.0f);
                                glows.push_back(Glow{ tip, 0.016f + 0.030f * drag, Fade(Color{255, 95, 25, 255}, (0.55f + 0.45f * drag) * fl) });
                                glows.push_back(Glow{ tip, 0.007f + 0.010f * drag, Fade(Color{255, 220, 150, 255}, 0.9f * fl) });
                                if (!paused) {                                  // smoke keeps rising off the tip even when you're not pulling
                                    wispAcc += dt * 24.0f;
                                    while (wispAcc >= 1.0f) {
                                        EmitWisp(puffs, Vector3Add(tip, Vector3{RandRange(-0.004f, 0.004f), 0.004f, RandRange(-0.004f, 0.004f)}), inh, hazeLevel);
                                        wispAcc -= 1.0f;
                                    }
                                }
                            }
                            if (xA > 0.25f && lightingT > 0.0f) {               // the LEFT hand brings the lighter while you light it
                                const float ls = items[SLOT_LIGHTER].heldLen / kLighterLen;
                                const Matrix ML = HeldMatrix(MatrixScale(ls, ls, ls), Vector3Add(hp.lc, off), hp.la, 0.0f, cam);
                                DrawLighter(gfx, ML, Color{30, 150, 165, 255});
                                if (lightingT > 0.25f) {
                                    const Vector3 fp = Vector3Transform(Vector3{0.0f, 0.038f, 0.0f}, ML);
                                    const float fl = 0.85f + 0.15f * sinf(t * 31.0f);
                                    glows.push_back(Glow{ fp, 0.034f * fl, Fade(Color{255, 170, 60, 255}, 0.9f) });
                                    glows.push_back(Glow{ fp, 0.017f * fl, Fade(Color{255, 235, 170, 255}, 1.0f) });
                                }
                            }
                        } else if (equipped == SLOT_LIGHTER) {
                            const float sc = it.heldLen / kLighterLen;
                            M = HeldMatrix(MatrixScale(sc, sc, sc), c, hp.a, 0.0f, cam);
                            DrawLighter(gfx, M, Color{30, 150, 165, 255});
                            if (flameOn) {
                                const Vector3 fp = Vector3Transform(Vector3{0.0f, 0.038f, 0.0f}, M);
                                const float fl = 0.85f + 0.15f * sinf(t * 31.0f);
                                glows.push_back(Glow{ fp, 0.034f * fl, Fade(Color{255, 170, 60, 255}, 0.9f) });
                                glows.push_back(Glow{ fp, 0.017f * fl, Fade(Color{255, 235, 170, 255}, 1.0f) });
                            }
                        }
                    }
                }

                // ---- additive lights: LED flash, ember, flame
                if (!glows.empty()) {
                    rlDisableDepthMask();
                    BeginBlendMode(BLEND_ADDITIVE);
                    for (const Glow& g : glows)
                        DrawBillboardPro(cam, glowTex, Rectangle{0, 0, 128, 128}, g.pos, cam.up,
                                         Vector2{g.size, g.size}, Vector2{g.size * 0.5f, g.size * 0.5f}, 0.0f, g.col);
                    EndBlendMode();
                    rlEnableDepthMask();
                }

                // ---- smoke: sorted far -> near, depth-tested but not depth-writing, so it layers like real haze
                if (!puffs.empty()) {
                    std::sort(puffs.begin(), puffs.end(), [&](const Puff& a, const Puff& b) {
                        return Vector3DistanceSqr(a.pos, cam.position) > Vector3DistanceSqr(b.pos, cam.position);
                    });
                    rlDisableDepthMask();
                    for (const Puff& p : puffs) {
                        const float u = p.age / p.life;
                        const float size = Lerp(p.size0, p.size1, sqrtf(u));
                        float alpha = (u < 0.10f ? u / 0.10f : powf(1.0f - (u - 0.10f) / 0.90f, 1.4f)) * 0.13f * p.strength;
                        if (p.tag == 1) alpha *= Clamp(hazeLevel * 1.6f, 0.0f, 1.0f) * 0.6f;               // hotbox haze follows the room's smoke level
                        alpha *= Clamp((sqrtf(Vector3DistanceSqr(p.pos, cam.position)) - 0.10f) / 0.30f, 0.0f, 1.0f);   // no popping at the lens
                        DrawBillboardPro(cam, smokeTex[p.tex], Rectangle{0, 0, 256, 256}, p.pos, cam.up,
                                         Vector2{size, size}, Vector2{size * 0.5f, size * 0.5f}, p.rot, Fade(p.tint, Clamp(alpha, 0.0f, 1.0f)));
                    }
                    rlEnableDepthMask();
                }

                rlEnableBackfaceCulling();
            EndMode3D();
        EndTextureMode();

        // ---- pass A: feedback trails (strain decides how smeary)
        {
            const float persist = Clamp(weed * 0.58f * curStyle.trail + booze * 0.30f, 0.0f, 0.68f);
            const float trail = powf(persist, dt * 60.0f);
            const float zoom  = weed * 0.006f * dt * 60.0f;
            SetShaderValue(trailSh, locTrail, &trail, SHADER_UNIFORM_FLOAT);
            SetShaderValue(trailSh, locZoom, &zoom, SHADER_UNIFORM_FLOAT);
            BeginTextureMode(accum);
                BeginShaderMode(trailSh);
                    SetShaderValueTexture(trailSh, locPrevTex, prev.texture);
                    DrawTextureRec(scene.texture, Rectangle{0, 0, sw, -sh}, Vector2{0, 0}, WHITE);
                EndShaderMode();
            EndTextureMode();
        }

        // ---- pass B + HUD
        {
            const float tm = t;
            const float led = ((equipped == SLOT_CART || equipped == SLOT_NIC) ? ledLevel : 0.0f) * 0.55f;
            const Vector3 tint{ curStyle.tr, curStyle.tg, curStyle.tb };
            SetShaderValue(postSh, locTime,  &tm,    SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locWeed,  &weed,  SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locBooze, &booze, SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locNic,   &nic,   SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locRush,  &rushE, SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locHaze,  &hazeLevel, SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locLed,   &led,   SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locCough, &coughFx, SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locWSleepy, &curStyle.sleepy, SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locWEnergy, &curStyle.energy, SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locWWarp,   &curStyle.warp,   SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locWSat,    &curStyle.sat,    SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locWRed,    &curStyle.red,    SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locWSoft,   &curStyle.soft,   SHADER_UNIFORM_FLOAT);
            SetShaderValue(postSh, locWTint,   &tint,            SHADER_UNIFORM_VEC3);
        }
        BeginDrawing();
            ClearBackground(BLACK);
            BeginShaderMode(postSh);
                DrawTextureRec(accum.texture, Rectangle{0, 0, sw, -sh}, Vector2{0, 0}, WHITE);
            EndShaderMode();

            const int cx = (int)(sw * 0.5f), cyy = (int)(sh * 0.5f);
            if (!stashOpen && !rolling) DrawCircleV(Vector2{(float)cx, (float)cyy}, 2.5f, Color{255, 255, 255, 150});

            if (!prompt.empty() && !stashOpen && !rolling) DrawTextCentered(prompt.c_str(), cx, (int)(sh * 0.62f), 26, WHITE);
            if (toastTimer > 0.0f && !toast.empty())
                DrawTextCentered(toast.c_str(), cx, (int)(sh * 0.14f), 26, Fade(Color{255, 225, 140, 255}, Clamp(toastTimer / 0.6f, 0.0f, 1.0f)));
            if (bannerT > 0.0f && !banner.empty())                                                  // strain banner when you equip
                DrawTextCentered(banner.c_str(), cx, (int)(sh * 0.20f), 22, Fade(bannerCol, Clamp(bannerT / 0.8f, 0.0f, 1.0f)));
            if (inspecting && equipped == SLOT_CART && inspectT > 2.6f) {                           // what you SEE tells you the quality
                const Cart& c = curCartRef();
                const char* v = c.q > 0.65f ? "Thick oil - barely moves.  Good cart, it'll last."
                              : (c.q < 0.35f ? "Thin oil - runs fast.  Boof, it'll drain quick."
                                             : "Medium oil.  So-so.");
                DrawTextCentered(v, cx, (int)(sh * 0.30f), 24, Color{255, 235, 170, 255});
            }
            if (inspecting && equipped == SLOT_NIC)
                DrawTextCentered(TextFormat("%d puffs left", (int)nicPuffs), cx, (int)(sh * 0.30f), 24, Color{150, 205, 255, 255});
            if (inspecting) DrawTextCentered("[M] stop inspecting", cx, (int)(sh * 0.36f), 16, Color{255, 255, 255, 120});
            if (equipped == SLOT_CART && curCartRef().design == D_PEN && !curCartRef().attached && !screwing && !inspecting)
                DrawTextCentered("[F]  screw the cart onto your battery", cx, (int)(sh * 0.56f), 24, Color{255, 235, 170, 255});

            // ---- hold bar (how long you've been pulling)
            if (inhaling && equipped == SLOT_CART) {
                const int bw = 220, bx = cx - bw / 2, by = (int)(sh * 0.68f);
                DrawRectangle(bx, by, bw, 8, Color{255, 255, 255, 40});
                DrawRectangle(bx, by, (int)(bw * Clamp(holdTime / 5.0f, 0.0f, 1.0f)), 8, holdTime > 3.5f ? Color{255, 140, 60, 255} : Color{255, 205, 60, 255});
            }

            // ---- hotbar (your bag)
            {
                const int slotW = 112, slotH = 62, gap = 8;
                const int total = SLOT_COUNT * slotW + (SLOT_COUNT - 1) * gap;
                const int x0 = cx - total / 2, y0 = (int)sh - slotH - 14;
                for (int i = 0; i < SLOT_COUNT; i++) {
                    const int x = x0 + i * (slotW + gap);
                    const bool sel = (i == equipped);
                    float amt = -1.0f; const char* label = items[i].name;
                    switch (i) {
                        case SLOT_CART: {
                            const Cart& c = curCartRef();
                            label = TextFormat("Cart %c", 'A' + curCart);
                            amt = (c.sB >= 0) ? (c.oil[0] + c.oil[1]) * 0.5f : c.oil[0]; break; }
                        case SLOT_WHISKEY: amt = whiskeyVol; break;
                        case SLOT_NIC:     amt = nicPuffs / 15000.0f; break;
                        case SLOT_JOINT:   label = jointCount > 0 ? TextFormat("Joint %d/%d%s", curJoint + 1, jointCount, joints[curJoint].lit ? "*" : "") : "Joint -";
                                           amt = jointCount > 0 ? joints[curJoint].life : -1.0f; break;
                        case SLOT_LIGHTER: amt = lighterFuel; break;
                        default: break;
                    }
                    const bool empty = (amt >= 0.0f && amt <= 0.02f) || (i == SLOT_JOINT && jointCount == 0);
                    DrawRectangle(x, y0, slotW, slotH, Color{0, 0, 0, (unsigned char)(sel ? 170 : 110)});
                    DrawRectangleLines(x, y0, slotW, slotH, sel ? items[i].accent : Color{255, 255, 255, 50});
                    DrawTextShadow(TextFormat("%d", i + 1), x + 7, y0 + 5, 14, Color{255, 255, 255, 140});
                    DrawTextShadow(label, x + 22, y0 + 6, 16, empty ? Color{255, 110, 110, 255} : (sel ? WHITE : Color{210, 210, 225, 220}));
                    if (amt >= 0.0f) {
                        DrawRectangle(x + 8, y0 + slotH - 16, slotW - 16, 6, Color{255, 255, 255, 40});
                        DrawRectangle(x + 8, y0 + slotH - 16, (int)((slotW - 16) * Clamp(amt, 0.0f, 1.0f)), 6, empty ? Color{255, 90, 90, 255} : items[i].accent);
                    }
                    if (amt >= 0.0f && amt <= 0.02f) DrawTextShadow("EMPTY", x + 22, y0 + 28, 14, Color{255, 110, 110, 255});
                }
            }

            // ---- feel meters + room haze
            {
                const int bx = 20, bw = 170, bh = 8;
                int by = (int)sh - 28 - 36 * SUB_COUNT;
                const char* names[SUB_COUNT] = { "Weed", "Booze - woozy", "Nic - buzz" };
                const Color cols[SUB_COUNT] = { Color{170, 235, 120, 255}, Color{255, 170, 70, 255}, Color{110, 215, 255, 255} };
                for (int i = 0; i < SUB_COUNT; i++) {
                    DrawTextShadow(i == SUB_WEED ? TextFormat("Weed - %s", curStyle.sleepy > curStyle.energy + 0.2f ? "heavy" : (curStyle.energy > curStyle.sleepy + 0.2f ? "buzzy" : "balanced")) : names[i], bx, by - 18, 16, cols[i]);
                    DrawRectangle(bx, by, bw, bh, Color{255, 255, 255, 40});
                    DrawRectangle(bx, by, (int)(bw * Clamp(sub[i].level, 0.0f, 1.0f)), bh, cols[i]);
                    by += 36;
                }
                DrawTextShadow("Room smoke", bx, by - 18, 16, Color{200, 205, 215, 255});
                DrawRectangle(bx, by, bw, bh, Color{255, 255, 255, 40});
                DrawRectangle(bx, by, (int)(bw * Clamp(hazeLevel, 0.0f, 1.0f)), bh, Color{200, 205, 215, 255});
            }

            // ---- trick + notifications (top right)
            {
                const char* tn[4] = { "off", "rings", "ghost", "dragon" };
                DrawTextShadow(TextFormat("[T] Trick: %s", tn[trick]), (int)sw - 230, 16, 16, trick ? Color{255, 235, 170, 255} : Color{200, 200, 215, 150});
                int ny = 46;
                for (const Notif& n : notifs) {
                    const float a = Clamp(n.t / 0.6f, 0.0f, 1.0f);
                    const int tw = MeasureText(n.text.c_str(), 18);
                    DrawRectangle((int)sw - tw - 44, ny - 6, tw + 32, 30, Color{0, 0, 0, (unsigned char)(150 * a)});
                    DrawRectangle((int)sw - tw - 44, ny - 6, 4, 30, Fade(Color{255, 205, 60, 255}, a));
                    DrawText(n.text.c_str(), (int)sw - tw - 30, ny, 18, Fade(WHITE, a));
                    ny += 36;
                }
            }

            if (showHelp) {
                const int x = 20, y = 16;
                DrawTextShadow("CHILL VOID", x, y, 24, WHITE);
                const Color hc{210, 210, 225, 220};
                DrawTextShadow("WASD move   Shift sprint   Mouse look   (you can stand on the bed)", x, y + 30, 16, hc);
                DrawTextShadow("1-5 equip (press again: next cart / joint)   Q holster   LMB hold = inhale", x, y + 50, 16, hc);
                DrawTextShadow("M inspect (cart / slushie)   F screw cart on   C switch chamber   T trick", x, y + 70, 16, hc);
                DrawTextShadow("E at the table = roll a joint   E at the dresser = stash", x, y + 90, 16, hc);
                DrawTextShadow("Hold a cart too long = blinker.  Smoke lingers - hotbox it.", x, y + 110, 16, hc);
                DrawTextShadow("R sober up   F1 hide help   ESC pause", x, y + 130, 16, hc);
            }

            // =================================== rolling panel ===================================
            if (rolling) {
                const int pw = 760, ph = 330, px = cx - pw / 2, py = cyy - ph / 2 + 40;
                DrawRectangle(px, py, pw, ph, Color{10, 12, 18, 215});
                DrawRectangleLines(px, py, pw, ph, Color{255, 255, 255, 70});
                DrawTextCentered(TextFormat("ROLLING  -  %s  (%.1f g in the jar)", kStrains[jarStrain].name, jarGrams), cx, py + 14, 22, Color{170, 235, 120, 255});
                const Rectangle paper{ (float)(cx - 230), (float)(py + 120), 460.0f, 120.0f };
                const float thick = (rollStage >= 2) ? Lerp(120.0f, 34.0f, Clamp(rollProg, 0.0f, 1.0f)) : 120.0f;
                const Rectangle pr{ paper.x, paper.y + (120.0f - thick) * 0.5f, paper.width, thick };
                DrawRectangleRec(pr, Color{238, 232, 210, 255});
                DrawRectangleLines((int)pr.x, (int)pr.y, (int)pr.width, (int)pr.height, Color{150, 140, 110, 255});
                if (rollStage == 1) {
                    const float h = 60.0f * rollFill;
                    for (int i = 0; i < 90; i++) {                                                 // flower strewn along the crease
                        const float fx = paper.x + 16 + (float)((i * 37) % 430);
                        const float fy = paper.y + 60 + sinf((float)i * 1.7f) * h * 0.5f;
                        if ((float)i / 90.0f < rollFill) DrawCircle((int)fx, (int)fy, 3.2f, Color{90, 150, 60, 255});
                    }
                    DrawTextCentered("HOLD LEFT MOUSE to fill the paper.  Release when it looks right (aim for the green zone).", cx, py + 60, 18, WHITE);
                    const int gx = px + pw - 70, gy = py + 80, gh = 180;                           // fill gauge with target zone
                    DrawRectangleLines(gx, gy, 24, gh, WHITE);
                    DrawRectangle(gx + 1, gy + 1 + (int)((gh - 2) * (1.0f - 0.75f)), 22, (int)((gh - 2) * 0.25f), Color{80, 200, 90, 120});
                    DrawRectangle(gx + 1, gy + gh - 1 - (int)((gh - 2) * rollFill), 22, (int)((gh - 2) * rollFill), Color{170, 235, 120, 255});
                } else if (rollStage == 2) {
                    DrawTextCentered("HOLD LEFT MOUSE and sweep the mouse side to side - smooth and steady, not too fast.", cx, py + 60, 18, WHITE);
                    DrawRectangle(px + 40, py + 270, pw - 80, 10, Color{255, 255, 255, 40});
                    DrawRectangle(px + 40, py + 270, (int)((pw - 80) * Clamp(rollProg, 0.0f, 1.0f)), 10, Color{170, 235, 120, 255});
                } else if (rollStage == 3) {
                    DrawTextCentered("LICK + SEAL: click when the marker is in the green.", cx, py + 60, 18, WHITE);
                    const int bx = px + 80, bw = pw - 160, by = py + 270;
                    DrawRectangle(bx, by, bw, 14, Color{255, 255, 255, 40});
                    DrawRectangle(bx + (int)(bw * 0.40f), by, (int)(bw * 0.20f), 14, Color{80, 200, 90, 200});
                    DrawRectangle(bx + (int)(bw * sealPos) - 3, by - 6, 6, 26, WHITE);
                } else if (rollStage == 4) {
                    DrawTextCentered("CLICK to twist the end.  Done!", cx, py + 60, 20, Color{255, 235, 170, 255});
                }
                DrawTextCentered("ESC to stop", cx, py + ph - 22, 14, Color{200, 200, 215, 150});
            }

            // =================================== stash menu ===================================
            if (stashOpen) {
                auto button = [&](Rectangle r, const char* label, bool sel, Color accent, int fs) -> bool {
                    const Vector2 mp = GetMousePosition();
                    const bool hot = CheckCollisionPointRec(mp, r);
                    DrawRectangleRec(r, sel ? Color{accent.r, accent.g, accent.b, 60} : Color{255, 255, 255, (unsigned char)(hot ? 38 : 16)});
                    DrawRectangleLines((int)r.x, (int)r.y, (int)r.width, (int)r.height, sel ? accent : Color{255, 255, 255, 70});
                    DrawText(label, (int)r.x + 10, (int)r.y + ((int)r.height - fs) / 2, fs, WHITE);
                    return hot && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
                };
                const int pw = 1060, ph = 600, px = cx - pw / 2, py = cyy - ph / 2;
                DrawRectangle(0, 0, (int)sw, (int)sh, Color{0, 0, 0, 120});
                DrawRectangle(px, py, pw, ph, Color{10, 12, 18, 235});
                DrawRectangleLines(px, py, pw, ph, Color{255, 255, 255, 80});
                DrawText("STASH", px + 20, py + 14, 28, WHITE);
                DrawText("[E] / ESC to close", px + pw - 190, py + 20, 16, Color{200, 200, 215, 170});

                DrawText("CARTS  -  pick a bag slot, then click a cart to put it in", px + 20, py + 58, 18, Color{255, 205, 60, 255});
                for (int s = 0; s < 3; s++) {
                    const Rectangle r{ (float)(px + 20 + s * 70), (float)(py + 86), 62.0f, 32.0f };
                    if (button(r, TextFormat("Slot %c", 'A' + s), stashSlot == s, Color{255, 205, 60, 255}, 16)) stashSlot = s;
                }
                for (int i = 0; i < 8; i++) {
                    const Cart& c = stash[i];
                    const Rectangle r{ (float)(px + 20), (float)(py + 128 + i * 52), 600.0f, 46.0f };
                    int inSlot = -1; for (int s = 0; s < 3; s++) if (bag[s] == i) inSlot = s;
                    const std::string title = CartTitle(c);
                    if (button(r, "", inSlot >= 0, TypeColor(kStrains[c.sA].type), 16)) {
                        int other = -1; for (int s = 0; s < 3; s++) if (bag[s] == i) other = s;
                        if (other >= 0 && other != stashSlot) { const int tmp = bag[stashSlot]; bag[stashSlot] = i; bag[other] = tmp; }
                        else bag[stashSlot] = i;
                        if (equipped == SLOT_CART) showBanner();
                    }
                    DrawText(title.c_str(), (int)r.x + 10, (int)r.y + 6, 16, WHITE);
                    DrawText(c.attached || c.design != D_PEN ? "all-in-one" : "needs battery (screw on)", (int)r.x + 10, (int)r.y + 26, 13, Color{190, 195, 210, 200});
                    const float oilAvg = (c.sB >= 0) ? (c.oil[0] + c.oil[1]) * 0.5f : c.oil[0];
                    DrawRectangle((int)r.x + 400, (int)r.y + 30, 120, 6, Color{255, 255, 255, 40});
                    DrawRectangle((int)r.x + 400, (int)r.y + 30, (int)(120 * oilAvg), 6, oilAvg <= 0.02f ? Color{255, 90, 90, 255} : Color{255, 205, 60, 255});
                    if (inSlot >= 0) DrawText(TextFormat("BAG %c", 'A' + inSlot), (int)r.x + 540, (int)r.y + 14, 16, Color{255, 205, 60, 255});
                }

                DrawText("FLOWER JAR  -  click a strain to put a fresh jar on the table", px + 650, py + 58, 18, Color{170, 235, 120, 255});
                for (int i = 0; i < kStrainCount; i++) {
                    const Rectangle r{ (float)(px + 650), (float)(py + 88 + i * 34), 390.0f, 30.0f };
                    if (button(r, TextFormat("%s   -   %s", kStrains[i].name, kStrains[i].type), jarStrain == i, TypeColor(kStrains[i].type), 16)) {
                        jarStrain = i; jarGrams = 3.5f; notify(std::string("Jar on the table: ") + kStrains[i].name);
                    }
                }
                DrawText("SUPPLIES", px + 650, py + 340, 18, Color{150, 205, 255, 255});
                if (button(Rectangle{ (float)(px + 650), (float)(py + 368), 390.0f, 32.0f }, TextFormat("Fresh slushie vape  (%d in stock)", stockSlushie), false, Color{90, 175, 255, 255}, 16) && stockSlushie > 0) { stockSlushie--; nicPuffs = 15000.0f; notify("New slushie: 15000 puffs"); }
                if (button(Rectangle{ (float)(px + 650), (float)(py + 406), 390.0f, 32.0f }, TextFormat("Fresh whiskey bottle  (%d in stock)", stockWhiskey), false, Color{255, 170, 70, 255}, 16) && stockWhiskey > 0) { stockWhiskey--; whiskeyVol = 1.0f; notify("New bottle of whiskey"); }
                if (button(Rectangle{ (float)(px + 650), (float)(py + 444), 390.0f, 32.0f }, TextFormat("Lighter refill  (%d in stock)", stockLighter), false, Color{240, 150, 60, 255}, 16) && stockLighter > 0) { stockLighter--; lighterFuel = 1.0f; notify("Lighter refilled"); }
                if (button(Rectangle{ (float)(px + 650), (float)(py + 482), 390.0f, 32.0f }, "Refill all cart oil", false, Color{255, 205, 60, 255}, 16)) {
                    for (Cart& c : stash) { c.oil[0] = 1.0f; c.oil[1] = (c.sB >= 0) ? 1.0f : 0.0f; }
                    notify("All carts topped up");
                }
            }

            if (paused) {
                DrawRectangle(0, 0, (int)sw, (int)sh, Color{0, 0, 0, 150});
                DrawTextCentered("PAUSED", cx, cyy - 50, 48, WHITE);
                DrawTextCentered("click or ESC to resume    -    Q to quit", cx, cyy + 14, 22, Color{220, 220, 235, 255});
            }
        EndDrawing();

        std::swap(accum, prev);
    }

    if (audioOk) CloseAudioDevice();
    CloseWindow();
    return 0;
}
