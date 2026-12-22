// The shaders of both renderers: OpenGL on Linux compiles them as they are (GLSL 3.30), for Metal on macOS they are
// translated by macos/tools/translate_shaders.py, which has to be run after every change (a test reminds of it).
#pragma once

namespace shaders {

// pv_uniforms, and what several shaders use
inline constexpr const char* common = R"glsl(
layout(std140) uniform Scene {
    mat4 view, projection, inverse_projection;
    vec4 background_top, background_bottom;
    vec4 key_light, fill_light, rim_light;
    vec4 ambient;
    vec4 fog;
    vec4 viewport;
    vec4 options;
    vec4 occlusion;
};

bool perspective() { return fog.w > 0.5; }

vec3 linear(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c)); }
vec3 srgb(vec3 c) {
    c = clamp(c, 0.0, 1.0);
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));
}

// The line of sight through a point p of the camera's space
void sight(vec3 p, out vec3 origin, out vec3 direction) {
    if (perspective()) {
        origin = vec3(0.0);
        direction = normalize(p);
    } else {
        origin = vec3(p.xy, 0.0);
        direction = vec3(0.0, 0.0, -1.0);
    }
}

// Metal's depth runs from 0 to 1 after the projection too, OpenGL's from -1
#ifdef ZERO_TO_ONE
float depth_of(vec3 p) {
    vec4 c = projection * vec4(p, 1.0);
    return clamp(c.z / c.w, 0.0, 1.0);
}
vec3 position_at(vec2 uv, float depth) {
    vec4 p = inverse_projection * vec4(2.0 * uv - 1.0, depth, 1.0);
    return p.xyz / p.w;
}
#else
float depth_of(vec3 p) {
    vec4 c = projection * vec4(p, 1.0);
    return clamp(0.5 * c.z / c.w + 0.5, 0.0, 1.0);
}
vec3 position_at(vec2 uv, float depth) {
    vec4 p = inverse_projection * vec4(2.0 * vec3(uv, depth) - 1.0, 1.0);
    return p.xyz / p.w;
}
#endif

vec3 background_at(vec2 uv) { return mix(background_bottom.rgb, background_top.rgb, smoothstep(0.0, 1.0, uv.y)); }

float fog_at(float distance) { return 0.72 * fog.z * clamp((distance - fog.x) / max(fog.y - fog.x, 1e-3), 0.0, 1.0); }

// Light from the upper left, a weak one from the right, one from behind, and the sky; `highlight` apart
vec3 lit(vec3 albedo, vec3 n, vec3 v, float open, out float highlight) {
    float sky = mix(ambient.y, ambient.x, 0.5 * n.y + 0.5);
    float key = key_light.w * max(dot(n, key_light.xyz), 0.0) * mix(0.55, 1.0, open);
    float fill = fill_light.w * max(dot(n, fill_light.xyz), 0.0);
    float edge = pow(clamp(1.0 - dot(n, v), 0.0, 1.0), 3.0);   // clamped: rounding may give a product above 1, and a NaN
    float rim = rim_light.w * max(dot(n, rim_light.xyz), 0.0) * 1.5 + 0.10 * edge;
    vec3 h = normalize(key_light.xyz + v);
    highlight = ambient.z * pow(max(dot(n, h), 0.0), ambient.w) * open + 0.04 * edge * open;
    return albedo * (sky * open + key + fill * open) + albedo * rim * open;
}
)glsl";

// ---------------------------------------------------------------------------------------------- opaque parts

inline constexpr const char* sphere_vertex = R"glsl(
layout(location = 0) in vec4 centre_radius;
layout(location = 1) in vec4 colour;
layout(location = 2) in vec4 extra;
out vec3 at;
flat out vec4 ball;
flat out vec4 paint;
flat out vec2 kind;
void main() {
    vec3 c = (view * vec4(centre_radius.xyz, 1.0)).xyz;
    float r = centre_radius.w;
    vec2 q = 2.0 * vec2(gl_VertexID & 1, gl_VertexID >> 1) - 1.0;
    vec3 u = vec3(1.0, 0.0, 0.0), v = vec3(0.0, 1.0, 0.0);
    float s = r;
    if (perspective()) {
        // the outline of a sphere seen from near is wider than its radius
        float d = max(length(c), 1.0001 * r);
        vec3 w = -c / d;
        u = normalize(cross(abs(w.y) < 0.98 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), w));
        v = cross(w, u);
        s = r * d / sqrt(max(d * d - r * r, 1e-8));
    }
    at = c + (q.x * u + q.y * v) * s * 1.01;
    ball = vec4(c, r);
    paint = colour;
    kind = extra.xy;
    gl_Position = projection * vec4(at, 1.0);
}
)glsl";

inline constexpr const char* sphere_hit = R"glsl(
in vec3 at;
flat in vec4 ball;
flat in vec4 paint;
flat in vec2 kind;
bool hit(out vec3 p, out vec3 n) {
    vec3 o, d;
    sight(at, o, d);
    vec3 c = ball.xyz - o;
    float b = dot(c, d);
    vec3 off = c - b * d;
    float h = ball.w * ball.w - dot(off, off);
    if (h < 0.0) return false;
    p = o + (b - sqrt(h)) * d;
    n = (p - ball.xyz) / ball.w;
    return true;
}
)glsl";

inline constexpr const char* sphere_fragment = R"glsl(
layout(location = 0) out vec4 out_colour;
layout(location = 1) out vec4 out_normal;
void main() {
    vec3 p, n;
    if (!hit(p, n)) discard;
    gl_FragDepth = depth_of(p);
    out_colour = vec4(paint.rgb, kind.y);
    out_normal = vec4(n, kind.x);
}
)glsl";

inline constexpr const char* cylinder_vertex = R"glsl(
layout(location = 0) in vec4 a_radius;
layout(location = 1) in vec4 b_tag;
layout(location = 2) in vec4 colour_a;
layout(location = 3) in vec4 colour_b;
layout(location = 4) in vec4 extra;
out vec3 at;
flat out vec4 from;
flat out vec3 to;
flat out vec4 paint_a;
flat out vec4 paint_b;
flat out vec2 kind;
void main() {
    vec3 a = (view * vec4(a_radius.xyz, 1.0)).xyz, b = (view * vec4(b_tag.xyz, 1.0)).xyz;
    float r = a_radius.w;
    vec3 w = normalize(b - a);
    vec3 u = normalize(cross(abs(w.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), w)), v = cross(w, u);
    // the box around the bar, as a strip of 14 corners
    int bit = 1 << gl_VertexID;
    vec3 q = vec3((0x287a & bit) != 0 ? 1.0 : -1.0, (0x02af & bit) != 0 ? 1.0 : -1.0, (0x31e3 & bit) != 0 ? 1.0 : 0.0);
    at = mix(a, b, q.z) + (q.x * u + q.y * v) * r * 1.01;
    from = vec4(a, r);
    to = b;
    paint_a = colour_a;
    paint_b = colour_b;
    kind = vec2(b_tag.w, extra.x);
    gl_Position = projection * vec4(at, 1.0);
}
)glsl";

inline constexpr const char* cylinder_fragment = R"glsl(
in vec3 at;
flat in vec4 from;
flat in vec3 to;
flat in vec4 paint_a;
flat in vec4 paint_b;
flat in vec2 kind;
layout(location = 0) out vec4 out_colour;
layout(location = 1) out vec4 out_normal;
void main() {
    vec3 o, d;
    sight(at, o, d);
    // from a point near the bar, for the precision of the differences
    o += d * (dot(at - o, d) - 4.0 * from.w - distance(from.xyz, to));
    vec3 axis = to - from.xyz, oc = o - from.xyz;
    float aa = dot(axis, axis), ad = dot(axis, d), ao = dot(axis, oc);
    float k2 = aa - ad * ad, k1 = aa * dot(oc, d) - ao * ad, k0 = aa * dot(oc, oc) - ao * ao - from.w * from.w * aa;
    float h = k1 * k1 - k2 * k0;
    if (h < 0.0) discard;
    h = sqrt(h);
    float t = (-k1 - h) / max(k2, 1e-9), y = ao + t * ad;
    vec3 n;
    if (y > 0.0 && y < aa) {
        n = (oc + t * d - axis * y / aa) / from.w;
    } else {
        t = ((y < 0.0 ? 0.0 : aa) - ao) / ad;
        if (!(abs(k1 + k2 * t) < h)) discard;   // also when the line of sight lies in the plane of the end
        n = axis * sign(y) / sqrt(aa);
        y = y < 0.0 ? 0.0 : aa;
    }
    gl_FragDepth = depth_of(o + t * d);
    out_colour = vec4(y < 0.5 * aa ? paint_a.rgb : paint_b.rgb, kind.y);
    out_normal = vec4(normalize(n), kind.x);
}
)glsl";

inline constexpr const char* solid_vertex = R"glsl(
layout(location = 0) in vec4 position_tag;
layout(location = 1) in vec4 normal_glow;
layout(location = 2) in vec4 colour;
out vec3 normal;
out vec4 paint;
flat out vec2 kind;
void main() {
    normal = mat3(view) * normal_glow.xyz;
    paint = colour;
    kind = vec2(position_tag.w, normal_glow.w);
    gl_Position = projection * view * vec4(position_tag.xyz, 1.0);
}
)glsl";

inline constexpr const char* solid_fragment = R"glsl(
in vec3 normal;
in vec4 paint;
flat in vec2 kind;
layout(location = 0) out vec4 out_colour;
layout(location = 1) out vec4 out_normal;
void main() {
    out_colour = vec4(paint.rgb, kind.y);
    out_normal = vec4(normalize(normal), kind.x);
}
)glsl";

// ---------------------------------------------------------------------------------------------- surfaces

inline constexpr const char* surface_vertex = R"glsl(
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec4 colour;
out vec3 at;
out vec3 facing;
out vec3 place;
out vec3 straight;
out vec4 paint;
void main() {
    vec4 p = view * vec4(position, 1.0);
    at = p.xyz;
    place = position;
    straight = normal;
    facing = mat3(view) * normal;
    paint = colour;
    gl_Position = projection * p;
}
)glsl";

inline constexpr const char* surface_common = R"glsl(
uniform vec4 surface_colour;
uniform vec4 surface_style;
in vec3 at;
in vec3 facing;
in vec3 place;
in vec3 straight;
in vec4 paint;
vec3 own_colour() { return surface_style.z > 0.5 ? paint.rgb : surface_colour.rgb; }
)glsl";

// solid surfaces, and the lines of the mesh style: where the surface cuts the planes x, y, z = k * spacing
inline constexpr const char* surface_opaque = R"glsl(
layout(location = 0) out vec4 out_colour;
layout(location = 1) out vec4 out_normal;
void main() {
    vec3 n = normalize(facing);
    float glow = 0.0;
    if (surface_style.x > 1.5) {
        vec3 q = place / surface_style.y, w = fwidth(q) + 1e-6;
        vec3 px = abs(fract(q - 0.5) - 0.5) / w;
        vec3 flat_on = step(vec3(0.965), abs(normalize(straight)));   // a plane that touches the surface draws no line
        px += 1000.0 * flat_on;
        if (min(px.x, min(px.y, px.z)) > 0.62 * max(options.z, 1.0)) discard;
        glow = 0.35;
    }
    vec3 o, d;
    sight(at, o, d);
    if (dot(n, d) > 0.0) n = -n;
    out_colour = vec4(own_colour(), glow);
    out_normal = vec4(n, -3.0);
}
)glsl";

// one layer of the translucent parts: the nearest behind the layer before
inline constexpr const char* peel_common = R"glsl(
uniform sampler2D opaque_depth;
uniform sampler2D last_depth;
uniform int layer;
layout(location = 0) out vec4 out_colour;
void peel(float depth) {
    ivec2 px = ivec2(gl_FragCoord.xy);
    if (depth >= texelFetch(opaque_depth, px, 0).r) discard;
    if (layer > 0 && depth <= texelFetch(last_depth, px, 0).r + 1e-7) discard;
}
vec4 in_fog(vec3 colour, float alpha, float distance) {
    vec2 uv = gl_FragCoord.xy * viewport.zw;
    return vec4(mix(colour, background_at(uv) * alpha, fog_at(distance)), alpha);
}
)glsl";

inline constexpr const char* surface_glass = R"glsl(
void main() {
    peel(gl_FragCoord.z);
    vec3 n = normalize(facing), o, d;
    sight(at, o, d);
    vec3 v = -d;
    bool near = dot(n, v) > 0.0;
    if (!near) n = -n;
    float edge = pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 2.2);
    float body = surface_colour.a;
    // glass: clear where one looks straight through it, dense at the rim
    float alpha = near ? mix(body, 1.0, 0.62 * edge) : body * 0.55 + 0.30 * edge * (1.0 - body);
    vec3 base = linear(own_colour());
    float highlight;
    vec3 c = lit(base, n, v, 1.0, highlight);
    c += (0.25 + 0.75 * base) * edge * 0.42 * smoothstep(-0.4, 0.9, dot(n, key_light.xyz));
    highlight *= near ? 1.5 : 0.25;
    out_colour = in_fog(c * alpha + highlight, clamp(alpha + 0.6 * highlight, 0.0, 1.0), perspective() ? length(at) : -at.z);
}
)glsl";

inline constexpr const char* halo_fragment = R"glsl(
void main() {
    vec3 p, n;
    if (!hit(p, n)) discard;
    float depth = depth_of(p);
    peel(depth);
    gl_FragDepth = depth;
    vec3 o, d;
    sight(p, o, d);
    float edge = pow(clamp(1.0 + dot(n, d), 0.0, 1.0), 1.6);
    float alpha = clamp(paint.a * (0.55 + 1.3 * edge), 0.0, 1.0);
    out_colour = vec4(linear(paint.rgb) * (0.75 + 0.5 * edge) * alpha, alpha);
}
)glsl";

inline constexpr const char* slice_vertex = R"glsl(
uniform vec3 corners[4];
out vec2 uv;
void main() {
    uv = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    gl_Position = projection * view * vec4(corners[gl_VertexID], 1.0);
}
)glsl";

inline constexpr const char* slice_fragment = R"glsl(
uniform sampler2D picture;
in vec2 uv;
void main() {
    peel(gl_FragCoord.z);
    vec4 c = texture(picture, uv);
    out_colour = vec4(linear(c.rgb) * c.a, c.a);
}
)glsl";

// ---------------------------------------------------------------------------------------------- full-screen steps

inline constexpr const char* screen_vertex = R"glsl(
out vec2 uv;
void main() {
    vec2 q = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = q;
    gl_Position = vec4(2.0 * q - 1.0, 0.0, 1.0);
}
)glsl";

// How open the surroundings of a point are: scalable ambient obscurance (McGuire, Mara, Luebke 2012)
inline constexpr const char* occlusion_fragment = R"glsl(
uniform sampler2D depth_map;
uniform sampler2D normal_map;
uniform int samples;
in vec2 uv;
layout(location = 0) out vec4 out_open;
void main() {
    float depth = texture(depth_map, uv).r;
    if (depth >= 1.0) {
        out_open = vec4(1.0);
        return;
    }
    vec3 p = position_at(uv, depth), n = texture(normal_map, uv).xyz;
    float R = occlusion.x;
    float reach = R * projection[1][1] * 0.5 * viewport.y / (perspective() ? -p.z : 1.0);
    reach = min(reach, 0.25 * viewport.y);
    // another direction for every pixel and every picture of the series
    float turn = 6.2831853 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))) + 0.618034 * options.w);
    float sum = 0.0;
    for (int i = 0; i < samples; ++i) {
        float a = (float(i) + 0.5) / float(samples), angle = a * 6.2831853 * 7.0 + turn;
        vec2 q = uv + a * reach * vec2(cos(angle), sin(angle)) * viewport.zw;
        float s = textureLod(depth_map, q, 0.0).r;
        if (s >= 1.0) continue;
        vec3 v = position_at(q, s) - p;
        float vv = dot(v, v), vn = dot(v, n) - occlusion.y * (perspective() ? -p.z * 0.02 : 1.0);
        float f = max(R * R - vv, 0.0);
        sum += f * f * f * max(vn / (0.02 + vv), 0.0);
    }
    float open = max(0.0, 1.0 - sum * 5.0 * 0.62 / (pow(R, 6.0) * float(samples)));
    out_open = vec4(pow(open, 1.25));
}
)glsl";

// smooths the noise of the occlusion, not across edges
inline constexpr const char* blur_fragment = R"glsl(
uniform sampler2D open_map;
uniform sampler2D depth_map;
uniform vec2 direction;
in vec2 uv;
layout(location = 0) out vec4 out_open;
float away(vec2 q) { return -position_at(q, textureLod(depth_map, q, 0.0).r).z; }
void main() {
    float z = away(uv), sum = 0.0, weight = 0.0;
    for (int i = -4; i <= 4; ++i) {
        vec2 q = uv + float(i) * direction * viewport.zw * max(1.0, 0.75 * options.z);
        float w = exp(-0.09 * float(i * i)) * max(0.0, 1.0 - abs(away(q) - z) / (0.35 * occlusion.x));
        sum += w * textureLod(open_map, q, 0.0).r;
        weight += w;
    }
    out_open = vec4(weight > 0.0 ? sum / weight : texture(open_map, uv).r);
}
)glsl";

// light on the opaque parts, outlines, fog and the background
inline constexpr const char* shade_fragment = R"glsl(
uniform sampler2D colour_map;
uniform sampler2D normal_map;
uniform sampler2D depth_map;
uniform sampler2D open_map;
in vec2 uv;
layout(location = 0) out vec4 out_colour;
float line_at(vec2 q, float z, float tag) {
    float depth = textureLod(depth_map, q, 0.0).r;
    if (depth >= 1.0) return 1.0;
    float other = -position_at(q, depth).z;
    float t = textureLod(normal_map, q, 0.0).w;
    return max(step(0.35, other - z), abs(t - tag) > 0.5 && other > z - 0.05 ? 1.0 : 0.0);
}
void main() {
    float depth = texture(depth_map, uv).r;
    vec3 back = background_at(uv);
    if (depth >= 1.0) {
        out_colour = vec4(back, 1.0) * background_top.a;
        return;
    }
    vec3 p = position_at(uv, depth), o, d;
    sight(p, o, d);
    vec4 c = texture(colour_map, uv), nt = texture(normal_map, uv);
    vec3 n = normalize(nt.xyz), albedo = linear(c.rgb);
    float open = mix(1.0, texture(open_map, uv).r, options.x), highlight;
    vec3 light = lit(albedo, n, -d, open, highlight) + highlight * (1.0 - c.a);
    light = mix(light, albedo, c.a);
    if (options.y > 0.5) {
        vec2 px = viewport.zw * 0.9 * max(options.z, 1.0);
        float z = -p.z, l = 0.0;
        for (int k = 0; k < 8; ++k) {
            float a = 0.7853982 * float(k);
            l += line_at(uv + px * vec2(cos(a), sin(a)), z, nt.w);
        }
        light *= 1.0 - 0.92 * clamp(l / 3.0, 0.0, 1.0);
    }
    float distance = perspective() ? length(p) : -p.z;
    out_colour = vec4(mix(light, back, fog_at(distance)), 1.0);
}
)glsl";

inline constexpr const char* copy_fragment = R"glsl(
uniform sampler2D picture;
in vec2 uv;
layout(location = 0) out vec4 out_colour;
void main() {
    // nothing that is not a number gets into the mean
    vec4 c = texelFetch(picture, ivec2(gl_FragCoord.xy), 0);
    if (any(isnan(c)) || any(isinf(c))) discard;
    out_colour = c;
}
)glsl";

// from linear light to the screen, with a little noise against bands in the gradients; edges of single pictures are
// smoothed (FXAA, T. Lottes)
inline constexpr const char* present_fragment = R"glsl(
uniform sampler2D picture;
uniform bool smooth_edges;
in vec2 uv;
layout(location = 0) out vec4 out_colour;
vec4 at_screen(vec2 q) {
    vec4 c = textureLod(picture, q, 0.0);
    return vec4(srgb(c.a > 0.0 ? c.rgb / c.a : c.rgb), c.a);
}
float luma(vec4 c) { return dot(c.rgb, vec3(0.299, 0.587, 0.114)) * c.a; }
void main() {
    vec4 c = at_screen(uv);
    if (smooth_edges) {
        vec2 px = viewport.zw;
        float m = luma(c), a = luma(at_screen(uv + vec2(-1, -1) * px)), b = luma(at_screen(uv + vec2(1, -1) * px));
        float e = luma(at_screen(uv + vec2(-1, 1) * px)), f = luma(at_screen(uv + vec2(1, 1) * px));
        float lo = min(m, min(min(a, b), min(e, f))), hi = max(m, max(max(a, b), max(e, f)));
        if (hi - lo > max(0.04, 0.12 * hi)) {
            vec2 dir = vec2(-((a + b) - (e + f)), (a + e) - (b + f));
            float reduce = max((a + b + e + f) * 0.03125, 0.0078125);
            dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), -8.0, 8.0) * px;
            vec4 A = 0.5 * (at_screen(uv - dir / 6.0) + at_screen(uv + dir / 6.0));
            vec4 B = 0.5 * A + 0.25 * (at_screen(uv - 0.5 * dir) + at_screen(uv + 0.5 * dir));
            float l = luma(B);
            c = l < lo || l > hi ? A : B;
        }
    }
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;
    out_colour = vec4((c.rgb + noise / 255.0) * c.a, c.a);
}
)glsl";

// ---------------------------------------------------------------------------------------------- overlay

inline constexpr const char* line_vertex = R"glsl(
layout(location = 0) in vec4 ends;
layout(location = 1) in vec4 width;
layout(location = 2) in vec4 colour;
out vec2 at;
flat out vec4 segment;
flat out float half_width;
flat out vec4 paint;
void main() {
    vec4 e = ends * options.z;
    float w = 0.5 * width.x * options.z;
    vec2 d = e.zw - e.xy;
    float l = length(d);
    vec2 u = l > 1e-3 ? d / l : vec2(1.0, 0.0), v = vec2(-u.y, u.x);
    vec2 q = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    at = e.xy + u * mix(-w - 2.0, l + w + 2.0, q.x) + v * mix(-w - 2.0, w + 2.0, q.y);
    segment = e;
    half_width = w;
    paint = colour;
    gl_Position = vec4(2.0 * at.x * viewport.z - 1.0, 1.0 - 2.0 * at.y * viewport.w, 0.0, 1.0);
}
)glsl";

inline constexpr const char* line_fragment = R"glsl(
in vec2 at;
flat in vec4 segment;
flat in float half_width;
flat in vec4 paint;
layout(location = 0) out vec4 out_colour;
void main() {
    vec2 d = segment.zw - segment.xy, p = at - segment.xy;
    float t = clamp(dot(p, d) / max(dot(d, d), 1e-6), 0.0, 1.0);
    float a = clamp(half_width + 0.5 - length(p - t * d), 0.0, 1.0) * paint.a;
    out_colour = vec4(paint.rgb * a, a);
}
)glsl";

inline constexpr const char* text_vertex = R"glsl(
layout(location = 0) in vec4 place;    // position in pixels, position in the texture
layout(location = 1) in float opacity;
out vec2 uv;
flat out float strength;
void main() {
    uv = place.zw;
    strength = opacity;
    gl_Position = vec4(2.0 * place.x * viewport.z - 1.0, 1.0 - 2.0 * place.y * viewport.w, 0.0, 1.0);
}
)glsl";

inline constexpr const char* text_fragment = R"glsl(
uniform sampler2D letters;
in vec2 uv;
flat in float strength;
layout(location = 0) out vec4 out_colour;
void main() { out_colour = texture(letters, uv) * strength; }
)glsl";

// ---------------------------------------------------------------------------------------------- glass panels

inline constexpr const char* soften_fragment = R"glsl(
uniform sampler2D picture;
uniform vec2 texel;
in vec2 uv;
layout(location = 0) out vec4 out_colour;
void main() {
    // the dual filter of M. Bjørge (2015): halves the picture and smooths it
    vec4 c = 4.0 * texture(picture, uv);
    c += texture(picture, uv + texel * vec2(-1, -1)) + texture(picture, uv + texel * vec2(1, -1));
    c += texture(picture, uv + texel * vec2(-1, 1)) + texture(picture, uv + texel * vec2(1, 1));
    out_colour = c / 8.0;
}
)glsl";

inline constexpr const char* spread_fragment = R"glsl(
uniform sampler2D picture;
uniform vec2 texel;
in vec2 uv;
layout(location = 0) out vec4 out_colour;
void main() {
    vec4 c = texture(picture, uv + texel * vec2(-2, 0)) + texture(picture, uv + texel * vec2(2, 0));
    c += texture(picture, uv + texel * vec2(0, -2)) + texture(picture, uv + texel * vec2(0, 2));
    c += 2.0 * (texture(picture, uv + texel * vec2(-1, -1)) + texture(picture, uv + texel * vec2(1, -1)));
    c += 2.0 * (texture(picture, uv + texel * vec2(-1, 1)) + texture(picture, uv + texel * vec2(1, 1)));
    out_colour = c / 12.0;
}
)glsl";

// The panels as panes of glass over the picture: what is behind them is blurred, bent at the rim and lit at the edges
inline constexpr const char* glass_vertex = R"glsl(
uniform vec4 pane;       // left, top, width, height in pixels
uniform float shade;     // of the soft shadow around it
out vec2 at;
void main() {
    vec2 q = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    at = pane.xy - shade + q * (pane.zw + 2.0 * shade);
    gl_Position = vec4(2.0 * at.x * viewport.z - 1.0, 1.0 - 2.0 * at.y * viewport.w, 0.0, 1.0);
}
)glsl";

inline constexpr const char* glass_fragment = R"glsl(
uniform sampler2D behind;
uniform vec4 pane;
uniform float corner;
uniform float shade;
uniform vec4 tint;       // colour and strength
uniform float dark;
uniform float visible;
in vec2 at;
layout(location = 0) out vec4 out_colour;
float outside(vec2 p) {
    vec2 q = abs(p) - 0.5 * pane.zw + corner;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - corner;
}
void main() {
    vec2 p = at - pane.xy - 0.5 * pane.zw;
    float s = outside(p), scale = max(options.z, 1.0);
    if (s > 0.5) {
        float a = mix(0.16, 0.34, dark) * exp(-3.2 * s / shade) * visible;
        float below = outside(p - vec2(0.0, 0.18 * shade));
        a *= clamp(1.0 - below / shade, 0.0, 1.0);
        out_colour = vec4(0.0, 0.0, 0.0, a);
        return;
    }
    vec2 e = vec2(0.7, 0.0);
    vec2 n = normalize(vec2(outside(p + e.xy) - outside(p - e.xy), outside(p + e.yx) - outside(p - e.yx)) + 1e-6);
    // the rim bends the light like the edge of a lens
    float rim = clamp(1.0 + s / (13.0 * scale), 0.0, 1.0);
    vec2 bent = at - n * rim * rim * rim * 26.0 * scale;
    vec3 c = texture(behind, vec2(bent.x * viewport.z, 1.0 - bent.y * viewport.w)).rgb;
    float grey = dot(c, vec3(0.299, 0.587, 0.114));
    c = mix(vec3(grey), c, 1.35);
    c = mix(c, tint.rgb, tint.a);
    // light on the edge: from the upper left, and its reflection opposite
    float edge = clamp(1.0 + s / (1.4 * scale), 0.0, 1.0) * clamp(0.5 - s, 0.0, 1.0);
    float facing = dot(n, normalize(vec2(-0.55, -0.83)));
    c += edge * (mix(0.55, 0.30, dark) * pow(max(facing, 0.0), 1.5) + mix(0.30, 0.16, dark) * pow(max(-facing, 0.0), 2.0) + mix(0.0, 0.05, dark));
    float a = clamp(0.5 - s, 0.0, 1.0) * visible;
    out_colour = vec4(clamp(c, 0.0, 1.0) * a, a);
}
)glsl";

}  // namespace shaders
