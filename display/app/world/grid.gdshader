// Ground with grid lines a fixed distance apart, so that movement over it is obvious. The lines come from the
// world position and stay about one pixel wide. They fade out where the cells get too small to tell apart, which
// would otherwise shimmer in a headset and paint the distance in the line colour.
shader_type spatial;

uniform vec3 ground_color : source_color = vec3(0.16, 0.24, 0.14);
uniform vec3 line_color : source_color = vec3(0.55, 0.65, 0.5);
uniform float cell_size_m = 10.0;

varying vec2 ground_position;

void vertex() {
	ground_position = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xz;
}

void fragment() {
	vec2 cells = ground_position / cell_size_m;
	vec2 cells_per_pixel = fwidth(cells);
	vec2 pixels_to_line = abs(fract(cells - 0.5) - 0.5) / cells_per_pixel;
	float line = 1.0 - min(min(pixels_to_line.x, pixels_to_line.y), 1.0);
	line *= 1.0 - smoothstep(0.1, 0.5, max(cells_per_pixel.x, cells_per_pixel.y));
	ALBEDO = mix(ground_color, line_color, line);
}
