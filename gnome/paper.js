import Cogl from 'gi://Cogl';
import GObject from 'gi://GObject';
import Shell from 'gi://Shell';

const uniforms = `
uniform vec4 ppFrame;
uniform vec4 ppFold;
uniform vec4 ppSource;
uniform vec4 ppSize;
`;

// Coordinate and color calculations match the native material. The window
// clone remains live and contributes pixels only inside the revealed shape.
const fragment = `
vec2 p = cogl_tex_coord0_in.st * ppSize.xy;
vec2 n = ppFrame.zw;
float t = dot(p - ppFrame.xy, n) - ppFold.x;
float r = max(0.001, ppFold.y);
float back = ppFold.z;
float blur = max(0.001, min(42., min(2.2 * r, ppFold.x * 0.65)));
bool source = p.x >= ppSource.x && p.y >= ppSource.y && p.x < ppSource.z && p.y < ppSource.w;
vec4 shade = vec4(0.067, 0.106, 0.169, 1.);
if (ppFold.x < 0.01 || t >= back + blur) {
    cogl_color_out = vec4(0.);
} else if (t < 0.) {
    float k = clamp(1. + t / blur, 0., 1.);
    float a = k * k * (0.32 + 0.18 * k);
    cogl_color_out = mix(source ? cogl_color_out : vec4(0.), shade, a);
} else {
    float s = min(t, back);
    float u = clamp(s / r, 0., 1.);
    float pi = 3.14159265;
    float arc = s < r ? r * (pi - asin(1. - u)) :
        pi * r + (s - r) * (ppFold.x - (pi - 1.) * r) / max(0.001, back - r);
    vec2 q = p - n * (t + arc - r);
    vec2 limits = min(q, ppSize.xy - q);
    float edge = min(min(limits.x, limits.y), back - t);
    if (edge < 0.) {
        float k = clamp(1. + edge / blur, 0., 1.);
        cogl_color_out = shade * (0.24 * k * k);
    } else {
        float light = sqrt(u * (2. - u)) * 0.86 + 0.14;
        float gloss = max(0., 1. - abs(u - 0.59) * 2.4);
        float taper = clamp((s - r) / max(1., back - r), 0., 1.);
        float lum = 158. + 77. * light + 25. * gloss * gloss - 17. * taper * taper;
        if (edge < 1.9) lum = edge < 0.75 ? 154. : 252.;
        cogl_color_out = vec4(clamp((vec3(lum) + vec3(-4., 1., 7.)) / 255., 0., 1.), 1.);
    }
}
`;

export const PaperEffect = GObject.registerClass(class PaperPeekEffect extends Shell.GLSLEffect {
    vfunc_build_pipeline() {
        this.add_glsl_snippet(Cogl.SnippetHook.FRAGMENT, uniforms, fragment, false);
    }

    update(f, frame, source) {
        const set = (name, values) => this.set_uniform_float(this.get_uniform_location(name), 4, values);
        set('ppFrame', [f.ox, f.oy, f.nx, f.ny]);
        set('ppFold', [f.depth, f.r, f.back, 0]);
        set('ppSize', [frame.width, frame.height, 0, 0]);
        const x = source.x - frame.x;
        const y = source.y - frame.y;
        set('ppSource', [x, y, x + source.width, y + source.height]);
        this.queue_repaint();
    }
});
