// The ten animations of Cortex. The formulas are the same as in `shim/cortex_idle.m` of Cortex.
// All animations use one accent colour and film grain. Colours are linear until `finish`.
// After a change, run `scripts/build.ps1`. It compiles each function that has `SV_Target`.

static const float PI = 3.14159265358979;
// The compiler warns about each pow, because it cannot prove that the first value is not negative. It never is here.
#pragma warning(disable: 3571)
// 	opography divides one signed integer for each pixel. The time for this is not important.
#pragma warning(disable: 3556)

struct Frame {
    float2 size;            // of the full animation, in pixels
    float seconds;
    float corner_radius;    // in pixels. 0 = square corners
    float4 accent;
    float2 hidden_offset;   // the part at the left and at the top that the settings window does not show
    float2 reserved;
    float4 corner_color;    // sRGB, the colour behind the round corners
};
cbuffer FrameBuffer : register(b0) { Frame frame; };

// One triangle that covers the display. Clockwise, because Direct3D does not draw the back of a triangle.
float4 idle_vertex(uint vertex_id : SV_VertexID) : SV_Position {
    return float4(vertex_id == 2 ? 3.0 : -1.0, vertex_id == 1 ? 3.0 : -1.0, 0.0, 1.0);
}

static float4 animation_position(float4 screen_position) { return screen_position + float4(frame.hidden_offset, 0.0, 0.0); }

// Metal writes a matrix as columns and HLSL writes it as rows. With this order, the same numbers give the same result.
static float2 times(float2x2 metal_matrix, float2 value) { return mul(value, metal_matrix); }

static float3 round_corners(float3 color, float2 pixel, Frame frame) {
    if (frame.corner_radius <= 0.0) return color;
    const float2 beyond = max(abs(pixel - 0.5 * frame.size) - 0.5 * frame.size + frame.corner_radius, 0.0);
    return lerp(color, frame.corner_color.rgb, saturate(length(beyond) - frame.corner_radius + 0.5));
}

static uint hash(uint2 cell) {
    uint h = cell.x * 0x9e3779b1u ^ cell.y * 0x85ebca77u;
    h = (h ^ (h >> 15)) * 0xc2b2ae3du;
    return h ^ (h >> 13);
}

static float corner(int2 cell, float2 offset) {
    const float angle = float(hash(uint2(cell)) & 0xffffu) * (2.0 * PI / 65536.0);
    return dot(float2(cos(angle), sin(angle)), offset);
}

static float noise(float2 p) {
    const float2 whole = floor(p), f = p - whole;
    const int2 cell = int2(whole);
    const float2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    return lerp(lerp(corner(cell, f), corner(cell + int2(1, 0), f - float2(1, 0)), u.x),
               lerp(corner(cell + int2(0, 1), f - float2(0, 1)), corner(cell + int2(1, 1), f - float2(1, 1)), u.x), u.y);
}

struct Palette {
    float3 accent;
    float3 hot;    // the accent at full strength
    float3 light;  // for highlights
    float3 black;  // almost black, with a trace of the accent
};

static Palette make_palette(Frame frame) {
    const float3 accent = frame.accent.rgb;
    const float3 full = accent / max(max(accent.r, accent.g), max(accent.b, 0.001));
    const Palette ink = {accent, lerp(full, 1.0, 0.035), lerp(full, 1.0, 0.41), accent * 0.008 + 0.0006};
    return ink;
}

static float2 centred(float4 position, Frame frame) { return (position.xy - 0.5 * frame.size) / frame.size.y; }

static float4 finish(float3 color, float2 p, float4 position, Frame frame, float grain_amount) {
    color *= 1.0 - 0.55 * smoothstep(0.35, 1.05, length(p));
    color = pow(max(color, 0.0) / (1.0 + color * 0.35), 1.0 / 2.2);
    const uint2 grain_cell = uint2(position.xy) + uint(frame.seconds * 12.0) * 61u;
    const float grain = float(hash(grain_cell) & 0xffffu) / 65535.0 - 0.5;
    return float4(round_corners(saturate(color + grain * grain_amount), position.xy, frame), 1.0);
}

static float surface_height(float2 p, float t) {
    const float2 warp = float2(noise(p + float2(0.0, t * 0.30)), noise(p + float2(5.2, 1.3 - t * 0.25)));
    return noise(p + warp * 1.7 + float2(t * 0.12, 0.0)) + 0.35 * noise(p * 1.9 - warp * 1.5 + float2(0.0, t * 0.1));
}

// A slow noise surface with light on it.
float4 liquid_metal(float4 screen_position : SV_Position) : SV_Target {
    const float4 position = animation_position(screen_position);
    const Palette ink = make_palette(frame);
    const float2 p = centred(position, frame);
    const float2 q = p * 1.05;
    const float t = frame.seconds * 0.35;
    const float step_size = 0.012;
    const float height = surface_height(q, t);
    const float2 slope = float2(surface_height(q + float2(step_size, 0), t), surface_height(q + float2(0, step_size), t)) - height;
    const float3 normal = normalize(float3(-slope / step_size * 0.55, 1.0));
    const float3 reflected = reflect(float3(0, 0, -1), normal);

    const float2 light = normalize(float2(-0.6, -0.8));
    const float along_light = dot(reflected.xy, light);
    const float band = smoothstep(0.42, 0.0, abs(along_light - 0.38));
    const float back_band = smoothstep(0.30, 0.0, abs(along_light + 0.62));
    const float edge = pow(1.0 - normal.z, 2.0);

    float3 color = lerp(ink.black, ink.accent * 0.20, smoothstep(-0.40, 0.60, height));
    color += ink.accent * (band * band * 0.90 + back_band * 0.16 + edge * 0.45);
    color += ink.light * pow(band, 9.0) * smoothstep(0.1, 0.5, height + 0.25) * 0.50;
    return finish(color, p, position, frame, 0.075);
}

// Soft colour points that move slowly and mix.
float4 mesh_gradient(float4 screen_position : SV_Position) : SV_Target {
    const float4 position = animation_position(screen_position);
    const Palette ink = make_palette(frame);
    const float2 p = centred(position, frame);
    const float t = frame.seconds * 0.22;
    const float2 q = p + 0.22 * float2(noise(p * 1.3 + float2(t, 3.1)), noise(p * 1.3 + float2(7.7, -t)));
    const float3 colors[6] = {ink.accent * 1.15, ink.black, ink.accent * 0.22, ink.black, ink.hot, ink.accent * 0.06};
    float3 color = 0.0;
    float total_weight = 0.0;
    for (int i = 0; i < 6; i++) {
        const float phase = float(i) * 2.399;
        const float2 colour_point = float2(0.72 * sin(t * (0.7 + 0.11 * i) + phase), 0.46 * cos(t * (0.9 - 0.07 * i) + phase * 1.7));
        const float2 offset = q - colour_point;
        const float weight = 1.0 / pow(dot(offset, offset) + 0.02, 2.1);
        color += colors[i] * weight;
        total_weight += weight;
    }
    return finish(color / total_weight, p, position, frame, 0.13);
}

// Thin threads that connect, from sine waves that bend each other.
float4 neuro_noise(float4 screen_position : SV_Position) : SV_Target {
    const float4 position = animation_position(screen_position);
    const Palette ink = make_palette(frame);
    const float2 p = centred(position, frame);
    const float t = frame.seconds * 0.45;
    const float2x2 turn = float2x2(cos(1.0), sin(1.0), -sin(1.0), cos(1.0));
    float2 q = p * 1.1;
    float2 bend = 0.0, sum = 0.0;
    float scale = 8.0;
    for (int i = 0; i < 15; i++) {
        q = times(turn, q);
        bend = times(turn, bend);
        const float2 wave = q * scale + float(i) + bend - t;
        bend += sin(wave);
        sum += (0.5 + 0.5 * cos(wave)) / scale;
        scale *= 1.2;
    }
    // The mean of the sum is 0.7. Only the high parts, the threads, give light.
    const float high = 1.2 * pow(sum.x + sum.y, 3.0);
    const float line_light = clamp(high + pow(high, 8.0) - 0.42, 0.0, 1.8);
    const float glow = 0.65 + 0.9 * noise(p * 1.4 + float2(t * 0.15, 0.0));
    float3 color = ink.black + ink.accent * line_light * 1.5 * glow;
    color += ink.light * min(line_light * line_light * 0.35, 0.9) * glow;
    return finish(color, p, position, frame, 0.075);
}

static float layered_noise(float2 p) {
    float sum = 0.0, strength = 0.6;
    for (int i = 0; i < 3; i++) {
        sum += strength * noise(p);
        p = times(float2x2(1.6, 1.2, -1.2, 1.6), p) + 3.7;
        strength *= 0.42;
    }
    return sum;
}

// Smoke that folds into itself, like ink in water.
float4 ink_smoke(float4 screen_position : SV_Position) : SV_Target {
    const float4 position = animation_position(screen_position);
    const Palette ink = make_palette(frame);
    const float2 p = centred(position, frame);
    const float t = frame.seconds * 0.10;
    const float2 q = p * 0.95 + float2(0.0, t * 0.6);
    const float2 first = float2(layered_noise(q + float2(t, 0.0)), layered_noise(q + float2(4.1, 2.3 - t)));
    const float2 second = float2(layered_noise(q + 2.6 * first + float2(1.7, 9.2 + t)), layered_noise(q + 2.6 * first + float2(8.3 - t, 2.8)));
    const float density = saturate(layered_noise(q + 2.4 * second) * 1.5 + 0.44);
    const float fold = saturate(length(second) * 1.5);
    float3 color = lerp(ink.black, ink.accent * 1.25, saturate(density * density * (0.35 + 1.2 * fold)));
    color += ink.light * pow(density, 7.0) * fold * 0.55;
    return finish(color, p, position, frame, 0.09);
}

// Printed dots that become larger and smaller as waves go through them.
float4 halftone(float4 screen_position : SV_Position) : SV_Target {
    const float4 position = animation_position(screen_position);
    const Palette ink = make_palette(frame);
    const float2 p = centred(position, frame);
    const float t = frame.seconds * 0.25;
    const float density = 34.0;
    const float2x2 turn = float2x2(0.8, 0.6, -0.6, 0.8);
    const float2 q = times(turn, p) * density;
    const float2 centre = times(transpose(turn), floor(q) + 0.5) / density;
    const float2 bend = float2(noise(centre * 1.6 + float2(t, 0.0)), noise(centre * 1.6 + float2(3.3, -t)));
    const float wave = 0.5 + 0.5 * sin(6.0 * noise(centre * 1.1 + bend + t * 0.3) + 5.0 * length(centre + bend * 0.5) - t * 4.0);
    const float radius = 0.06 + 0.46 * wave * wave;
    const float edge = density / frame.size.y;
    const float dot_shape = smoothstep(radius + edge, radius - edge, length(frac(q) - 0.5));
    const float3 color = lerp(ink.black * 1.5, lerp(ink.accent * 0.35, lerp(ink.accent, ink.hot, 0.5 * pow(wave, 6.0)), wave), dot_shape);
    return finish(color, p, position, frame, 0.075);
}

static float random_value(int2 cell) { return float(hash(uint2(cell)) & 0xffffu) / 65535.0; }

static float2x2 rotation(float angle) { return float2x2(cos(angle), sin(angle), -sin(angle), cos(angle)); }

// Light that bends around a black hole. The hole has the radius 1. Each ray moves in short steps.
float4 black_hole(float4 screen_position : SV_Position) : SV_Target {
    const float4 position = animation_position(screen_position);
    const Palette ink = make_palette(frame);
    const float2 p = centred(position, frame);
    const float t = frame.seconds;
    const float2x2 roll = rotation(-0.32 + 0.06 * sin(t * 0.07));
    const float2 screen = times(roll, float2(p.x, -p.y));
    const float2x2 lift = rotation(0.17 + 0.05 * sin(t * 0.05));
    float3 place = float3(0.0, 0.0, -13.0);
    float3 ray = normalize(float3(screen * 1.12, 1.0));
    place.yz = times(lift, place.yz);
    ray.yz = times(lift, ray.yz);
    const float3 turn = cross(place, ray);
    const float bend = 1.5 * dot(turn, turn);
    float3 light = 0.0;
    float open = 1.0;  // the part of the light that comes through the disc
    bool is_captured = false;
    [loop]
    for (int i = 0; i < 70; i++) {
        const float r2 = dot(place, place);
        const float r = sqrt(r2);
        if (r < 1.0) { is_captured = true; break; }
        if (r > 14.0 && dot(place, ray) > 0.0) break;
        const float step_size = clamp(r * 0.13, 0.05, 1.2);
        ray -= place * (bend / (r2 * r2 * r)) * step_size;
        const float3 next = place + ray * step_size;
        if (place.y * next.y < 0.0) {
            const float3 hit = lerp(place, next, place.y / (place.y - next.y));
            const float radius = length(hit.xz);
            const float inside = smoothstep(2.3, 2.9, radius) * smoothstep(7.6, 4.2, radius);
            if (inside > 0.0) {
                const float2 around = times(rotation(-t * 0.35), hit.xz) / radius;
                const float streaks = 0.55 + 0.9 * noise(float2(radius * 3.4, 0.0) + around * 1.3) + 0.5 * noise(float2(radius * 9.0, 5.0) + around * 2.1);
                // The side that moves to the viewer is brighter.
                const float side = 1.0 + 0.72 * hit.x / radius;
                const float heat = pow(3.0 / radius, 2.2);
                light += open * inside * saturate(streaks) * side * side * (ink.accent * 1.3 * heat + ink.light * 1.1 * heat * heat);
                open *= 1.0 - 0.75 * inside;
            }
        }
        place = next;
    }
    if (!is_captured) {
        const float3 direction = normalize(ray);
        const float2 sky = float2(atan2(direction.x, direction.z), asin(clamp(direction.y, -1.0, 1.0))) * 46.0;
        const float2 cell = floor(sky);
        const float chance = random_value(int2(cell));
        const float2 star = float2(random_value(int2(cell) + 71), random_value(int2(cell) + 173)) * 0.7 + 0.15;
        if (chance > 0.80) light += open * lerp(ink.light, 1.0, 0.4) * smoothstep(0.10, 0.0, length(sky - cell - star)) * (chance - 0.78) * 4.0;
        light += open * ink.accent * 0.016 * (1.0 + noise(sky * 0.06));
    }
    return finish(light + ink.black * 0.6, p * 0.8, position, frame, 0.06);
}

// Rows of sound waves. Each row hides the rows behind it.
float4 ridgelines(float4 screen_position : SV_Position) : SV_Target {
    const float4 position = animation_position(screen_position);
    const Palette ink = make_palette(frame);
    const float2 p = centred(position, frame);
    const float t = frame.seconds * 0.28;
    const float row_gap = 0.026, highest = 0.27;
    const float up = -p.y + 0.04;
    const float pixel = 1.0 / frame.size.y;
    const float middle = exp(-pow(abs(p.x) / 0.36, 2.6));
    float3 color = ink.black * 0.7;
    const int first_row = max(int(ceil((up - highest) / row_gap)), -14);
    const int last_row = min(int(ceil(up / row_gap)) + 1, 11);
    [loop]
    for (int row = first_row; row <= last_row; row++) {
        const float y = float(row);
        const float slow = noise(float2(p.x * 5.0 + y * 3.7, t + y * 0.31));
        const float fast = noise(float2(p.x * 15.0 - y * 5.1, t * 1.7 + y * 1.13));
        const float peak = pow(saturate(0.42 + slow * 0.95 + fast * 0.42), 2.0) * middle * highest * 0.98 + 0.0035 * noise(float2(p.x * 26.0, y * 9.0 + t));
        const float away = up - (y * row_gap + peak);
        if (away > pixel * 2.5) continue;
        const float slope = 1.0 + 9.0 * middle * abs(slow - noise(float2(p.x * 5.0 + 0.03 + y * 3.7, t + y * 0.31)));
        const float line_light = smoothstep(pixel * 2.6 * slope, pixel * 0.6, abs(away));
        const float ends = smoothstep(0.66, 0.52, abs(p.x));
        const float strength = saturate(peak / highest * 2.2);
        const float3 line_color = lerp(ink.accent * 0.75, ink.light * 1.1, strength);
        const float3 fill = ink.black * 0.7 + ink.accent * 0.16 * strength * smoothstep(-0.10, 0.0, away);
        if (away < 0.0) { color = lerp(fill, line_color, line_light * ends); break; }
        color = lerp(color, line_color, line_light * ends);
        if (line_light > 0.98) break;
    }
    return finish(color, p * 0.7, position, frame, 0.06);
}

// The height lines of a land that moves slowly. A band of light goes up the hills.
float4 topography(float4 screen_position : SV_Position) : SV_Target {
    const float4 position = animation_position(screen_position);
    const Palette ink = make_palette(frame);
    const float2 p = centred(position, frame);
    const float t = frame.seconds * 0.05;
    const float2 q = p * 1.5 + float2(t * 0.8, -t * 0.5);
    const float height = noise(q + 0.35 * noise(q * 1.7 + t)) + 0.38 * noise(q * 2.1 + float2(9.1, t * 1.3)) + 0.10 * noise(q * 4.7 - t);
    const float level = height * 17.0;
    const float width = max(fwidth(level), 0.0001);
    const float nearest = round(level);
    const bool is_main = int(nearest) % 5 == 0;
    const float line_light = smoothstep((is_main ? 1.9 : 1.15) * width, (is_main ? 0.7 : 0.1) * width, abs(level - nearest));
    const float band_place = frac(frame.seconds * 0.09) * 3.2 - 1.6;
    const float band = exp(-(height - band_place) * 6.0 * (height - band_place) * 6.0);
    const float hill = smoothstep(-0.7, 0.8, height);
    float3 color = ink.black + ink.accent * (0.02 + 0.13 * hill * hill + 0.10 * band);
    color = lerp(color, (is_main ? ink.accent * 1.1 : ink.accent * 0.42) + ink.light * band * 0.9, line_light * (0.55 + 0.45 * hill));
    return finish(color, p, position, frame, 0.06);
}

// Pieces of coloured glass that fold into a star. Each piece has its own light.
float4 kaleidoscope(float4 screen_position : SV_Position) : SV_Target {
    const float4 position = animation_position(screen_position);
    const Palette ink = make_palette(frame);
    const float2 p = centred(position, frame);
    const float t = frame.seconds * 0.12;
    const float wedge = PI / 6.0;
    const float radius = length(p);
    float angle = atan2(p.y, p.x) + t * 0.5;
    angle = abs(frac(angle / (2.0 * wedge)) - 0.5) * 2.0 * wedge;
    float2 q = radius * float2(cos(angle), sin(angle)) * 1.15;
    float scale = 1.15, edge = 1.0;
    int piece = 1;  // each fold cuts a piece in two
    for (int i = 0; i < 4; i++) {
        q -= float2(0.36 + 0.09 * sin(t * 1.3 + float(i)), 0.15 + 0.07 * cos(t * 1.7 - float(i) * 1.4));
        edge = min(edge, min(abs(q.x), abs(q.y)) / scale);
        piece = piece * 4 + (q.x > 0.0 ? 1 : 0) + (q.y > 0.0 ? 2 : 0);
        q = times(rotation(0.65 + 0.30 * sin(t * 0.8 + float(i) * 0.9)), abs(q)) * 1.18;
        scale *= 1.18;
    }
    const float chance = random_value(int2(piece, 5));
    const float shine = 0.5 + 0.5 * sin(frame.seconds * (0.35 + 0.5 * chance) + chance * 40.0);
    const float depth = smoothstep(0.0, 0.07, edge);
    float3 color = ink.accent * (0.05 + 0.75 * shine * shine * chance) * (0.45 + 0.55 * depth);
    color += ink.light * pow(shine, 10.0) * step(0.72, chance) * 0.45 * depth;
    color = lerp(ink.black, color, smoothstep(0.0012, 0.0038, edge));
    color += ink.light * 0.10 * smoothstep(0.010, 0.004, edge) * smoothstep(0.0025, 0.004, edge);
    return finish(color, p, position, frame, 0.06);
}

// Stars that go past at a high speed.
float4 warp_speed(float4 screen_position : SV_Position) : SV_Target {
    const float4 position = animation_position(screen_position);
    const Palette ink = make_palette(frame);
    const float2 middle = 0.05 * float2(sin(frame.seconds * 0.21), cos(frame.seconds * 0.17));
    const float2 p = centred(position, frame);
    const float2 q = p - middle;
    const float radius = length(q);
    const float around = atan2(q.y, q.x) / (2.0 * PI) + 0.5;
    float3 color = ink.black + ink.accent * 0.05 * exp(-radius * 2.5);
    for (int layer = 0; layer < 5; layer++) {
        const float count = 60.0 + 34.0 * float(layer);
        const float place = around * count;
        const int lane = int(floor(place));
        const float chance = random_value(int2(lane, layer * 31 + 7));
        const float speed = 0.16 + 0.22 * random_value(int2(lane, layer * 31 + 19));
        const float travel = frame.seconds * speed + chance * 9.0;
        // A new star in the lane after each trip.
        if (random_value(int2(lane + int(floor(travel)) * 509, layer)) < 0.45) continue;
        const float depth = frac(travel);
        const float star = 0.03 + 1.25 * pow(depth, 2.6);
        const float length_of_trail = 0.015 + 0.42 * star * (0.5 + speed);
        const float behind = star - radius;
        const float across = abs(frac(place) - 0.5) / count * 2.0 * PI * radius;
        const float thickness = 0.0007 + 0.0032 * star;
        const float trail = smoothstep(length_of_trail, 0.0, behind) * smoothstep(-thickness, thickness * 0.5, behind);
        const float shape = smoothstep(thickness, thickness * 0.25, across) * trail * smoothstep(0.0, 0.12, depth);
        color += shape * lerp(ink.accent * 1.3, ink.light * 1.5, trail * trail * trail);
    }
    color += ink.light * 0.10 * exp(-radius * 16.0);
    return finish(color, p * 0.6, position, frame, 0.06);
}
