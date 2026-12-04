#include <obs-module.h>
#include <graphics/graphics.h>
#include <util/platform.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SNOW_VERSION "1.0.0"
#define SNOW_URL "https://github.com/zombaksteam/obs-snow-plugin"

#define SNOW_DEFAULT_WIDTH 1920
#define SNOW_DEFAULT_HEIGHT 1080
#define SNOW_DEFAULT_COUNT 50
#define SNOW_DEFAULT_SPEED 1.0
#define SNOW_DEFAULT_MIN_RADIUS 1.0
#define SNOW_DEFAULT_MAX_RADIUS 5.0
#define SNOW_DEFAULT_WIND 2.0
/* Default color: rgba(255, 255, 255, 0.8) in OBS ABGR format */
#define SNOW_DEFAULT_COLOR 0xCCFFFFFFu

#define SNOW_MAX_COUNT 2000
#define SNOW_TEX_SIZE 64
#define SNOW_TICK_REF_SEC 0.025f
#define SNOW_TWO_PI 6.28318530718f

struct snowflake {
	float x;
	float y;
	float r;
	float d;
};

struct snow_source {
	obs_source_t *source;

	uint32_t width;
	uint32_t height;
	int count;
	float speed;
	float min_radius;
	float max_radius;
	float wind;
	uint32_t color;

	struct snowflake *flakes;
	int flakes_capacity;
	float angle;
	uint32_t rng_state;

	gs_texture_t *flake_tex;
	gs_texrender_t *texrender;
	bool tex_dirty;
};

static inline float rand_01(uint32_t *state)
{
	uint32_t x = *state;
	if (x == 0)
		x = 0x9E3779B9u;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	*state = x;
	return (float)(x & 0x00FFFFFFu) / 16777216.0f;
}

static inline float clampf(float v, float lo, float hi)
{
	if (v < lo)
		return lo;
	if (v > hi)
		return hi;
	return v;
}

static void init_flake(struct snow_source *s, struct snowflake *p)
{
	float w = (float)s->width;
	float h = (float)s->height;
	float r_min = s->min_radius;
	float r_max = s->max_radius;
	if (r_max < r_min)
		r_max = r_min;

	p->x = rand_01(&s->rng_state) * w;
	p->y = rand_01(&s->rng_state) * h;
	p->r = rand_01(&s->rng_state) * (r_max - r_min) + r_min;
	p->d = rand_01(&s->rng_state) * (float)s->count;
}

static void rebuild_flakes(struct snow_source *s, bool force_reinit)
{
	if (s->count < 1)
		s->count = 1;
	if (s->count > SNOW_MAX_COUNT)
		s->count = SNOW_MAX_COUNT;

	if (s->count > s->flakes_capacity) {
		struct snowflake *new_buf = (struct snowflake *)brealloc(
			s->flakes, (size_t)s->count * sizeof(struct snowflake));
		if (!new_buf)
			return;
		int old_cap = s->flakes_capacity;
		s->flakes = new_buf;
		s->flakes_capacity = s->count;
		for (int i = old_cap; i < s->count; i++)
			init_flake(s, &s->flakes[i]);
	}

	if (force_reinit && s->flakes) {
		for (int i = 0; i < s->count; i++)
			init_flake(s, &s->flakes[i]);
	}
}

static void rebuild_flake_texture(struct snow_source *s)
{
	if (s->flake_tex) {
		gs_texture_destroy(s->flake_tex);
		s->flake_tex = NULL;
	}

	uint8_t pixels[SNOW_TEX_SIZE * SNOW_TEX_SIZE * 4];
	float r_col = (float)(s->color & 0xFFu);
	float g_col = (float)((s->color >> 8) & 0xFFu);
	float b_col = (float)((s->color >> 16) & 0xFFu);
	float a_col = (float)((s->color >> 24) & 0xFFu) / 255.0f;

	const float center = ((float)SNOW_TEX_SIZE - 1.0f) * 0.5f;
	const float radius = center - 1.5f;

	for (int y = 0; y < SNOW_TEX_SIZE; y++) {
		for (int x = 0; x < SNOW_TEX_SIZE; x++) {
			float dx = (float)x - center;
			float dy = (float)y - center;
			float dist = sqrtf(dx * dx + dy * dy);
			float cov = clampf(radius + 0.5f - dist, 0.0f, 1.0f);
			float alpha = cov * a_col;

			size_t idx = ((size_t)y * SNOW_TEX_SIZE + (size_t)x) * 4;
			pixels[idx + 0] = (uint8_t)(r_col * alpha + 0.5f);
			pixels[idx + 1] = (uint8_t)(g_col * alpha + 0.5f);
			pixels[idx + 2] = (uint8_t)(b_col * alpha + 0.5f);
			pixels[idx + 3] = (uint8_t)(255.0f * alpha + 0.5f);
		}
	}

	const uint8_t *data_ptr = pixels;
	s->flake_tex = gs_texture_create(SNOW_TEX_SIZE, SNOW_TEX_SIZE, GS_RGBA,
					 1, &data_ptr, 0);
	s->tex_dirty = false;
}

static const char *snow_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("SnowSource");
}

static void snow_get_defaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, "width", SNOW_DEFAULT_WIDTH);
	obs_data_set_default_int(settings, "height", SNOW_DEFAULT_HEIGHT);
	obs_data_set_default_int(settings, "count", SNOW_DEFAULT_COUNT);
	obs_data_set_default_double(settings, "speed", SNOW_DEFAULT_SPEED);
	obs_data_set_default_double(settings, "min_radius", SNOW_DEFAULT_MIN_RADIUS);
	obs_data_set_default_double(settings, "max_radius", SNOW_DEFAULT_MAX_RADIUS);
	obs_data_set_default_double(settings, "wind", SNOW_DEFAULT_WIND);
	obs_data_set_default_int(settings, "color", (long long)SNOW_DEFAULT_COLOR);
	obs_data_set_default_string(
		settings, "author_info",
		"<a href=\"" SNOW_URL "\">" SNOW_URL "</a> &nbsp;(v" SNOW_VERSION ")");
}

static obs_properties_t *snow_get_properties(void *data)
{
	UNUSED_PARAMETER(data);
	obs_properties_t *props = obs_properties_create();

	obs_properties_add_int(props, "width", obs_module_text("Width"),
			       16, 7680, 1);
	obs_properties_add_int(props, "height", obs_module_text("Height"),
			       16, 4320, 1);
	obs_properties_add_int_slider(props, "count", obs_module_text("Count"),
				      1, SNOW_MAX_COUNT, 1);
	obs_properties_add_float_slider(props, "speed", obs_module_text("Speed"),
					0.1, 5.0, 0.05);
	obs_properties_add_float_slider(props, "min_radius",
					obs_module_text("MinRadius"),
					0.5, 30.0, 0.5);
	obs_properties_add_float_slider(props, "max_radius",
					obs_module_text("MaxRadius"),
					0.5, 30.0, 0.5);
	obs_properties_add_float_slider(props, "wind", obs_module_text("Wind"),
					0.0, 10.0, 0.1);
	obs_properties_add_color_alpha(props, "color",
				       obs_module_text("Color"));
	obs_properties_add_text(props, "author_info",
				obs_module_text("AuthorLabel"), OBS_TEXT_INFO);

	return props;
}

static void snow_update(void *data, obs_data_t *settings)
{
	struct snow_source *s = (struct snow_source *)data;

	uint32_t new_w = (uint32_t)obs_data_get_int(settings, "width");
	uint32_t new_h = (uint32_t)obs_data_get_int(settings, "height");
	if (new_w < 16)
		new_w = 16;
	if (new_h < 16)
		new_h = 16;

	int new_count = (int)obs_data_get_int(settings, "count");
	if (new_count < 1)
		new_count = 1;
	if (new_count > SNOW_MAX_COUNT)
		new_count = SNOW_MAX_COUNT;

	float new_min_r = (float)obs_data_get_double(settings, "min_radius");
	float new_max_r = (float)obs_data_get_double(settings, "max_radius");
	if (new_min_r < 0.5f)
		new_min_r = 0.5f;
	if (new_max_r < new_min_r)
		new_max_r = new_min_r;

	bool size_changed = (new_w != s->width || new_h != s->height);
	bool radius_changed = (fabsf(new_min_r - s->min_radius) > 0.001f ||
			       fabsf(new_max_r - s->max_radius) > 0.001f);

	s->width = new_w;
	s->height = new_h;
	s->count = new_count;
	s->speed = (float)obs_data_get_double(settings, "speed");
	s->min_radius = new_min_r;
	s->max_radius = new_max_r;
	s->wind = (float)obs_data_get_double(settings, "wind");

	uint32_t new_color = (uint32_t)obs_data_get_int(settings, "color");
	if (new_color != s->color) {
		s->color = new_color;
		s->tex_dirty = true;
	}

	rebuild_flakes(s, size_changed || radius_changed || s->flakes == NULL);
}

static void *snow_create(obs_data_t *settings, obs_source_t *source)
{
	struct snow_source *s =
		(struct snow_source *)bzalloc(sizeof(struct snow_source));
	s->source = source;
	s->rng_state = (uint32_t)(os_gettime_ns() ^ (uintptr_t)s);
	if (s->rng_state == 0)
		s->rng_state = 0x12345678u;
	s->tex_dirty = true;

	obs_enter_graphics();
	s->texrender = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	obs_leave_graphics();

	snow_update(s, settings);
	return s;
}

static void snow_destroy(void *data)
{
	struct snow_source *s = (struct snow_source *)data;
	if (!s)
		return;

	obs_enter_graphics();
	if (s->flake_tex) {
		gs_texture_destroy(s->flake_tex);
		s->flake_tex = NULL;
	}
	if (s->texrender) {
		gs_texrender_destroy(s->texrender);
		s->texrender = NULL;
	}
	obs_leave_graphics();

	if (s->flakes) {
		bfree(s->flakes);
		s->flakes = NULL;
	}
	bfree(s);
}

static void snow_video_tick(void *data, float seconds)
{
	struct snow_source *s = (struct snow_source *)data;
	if (!s->flakes || s->count <= 0)
		return;

	if (seconds <= 0.0f)
		return;
	if (seconds > 0.1f)
		seconds = 0.1f;

	float step = (seconds / SNOW_TICK_REF_SEC) * s->speed;
	s->angle += 0.01f * step;
	if (s->angle >= SNOW_TWO_PI)
		s->angle -= SNOW_TWO_PI;

	float sin_a = sinf(s->angle);
	float w = (float)s->width;
	float h = (float)s->height;

	for (int i = 0; i < s->count; i++) {
		struct snowflake *p = &s->flakes[i];
		p->y += (cosf(s->angle + p->d) + 1.0f + p->r * 0.5f) * step;
		p->x += (sin_a * s->wind) * step;

		if (p->x > w + 5.0f || p->x < -5.0f || p->y > h) {
			if (i % 3 > 0) {
				p->x = rand_01(&s->rng_state) * w;
				p->y = -10.0f;
			} else if (sin_a > 0.0f) {
				p->x = -5.0f;
				p->y = rand_01(&s->rng_state) * h;
			} else {
				p->x = w + 5.0f;
				p->y = rand_01(&s->rng_state) * h;
			}
		}
	}
}

static void snow_video_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);
	struct snow_source *s = (struct snow_source *)data;
	if (!s->texrender || !s->flakes || s->count <= 0)
		return;

	if (s->tex_dirty || !s->flake_tex)
		rebuild_flake_texture(s);
	if (!s->flake_tex)
		return;

	gs_effect_t *def_effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	if (!def_effect)
		return;
	gs_eparam_t *image_param = gs_effect_get_param_by_name(def_effect, "image");
	if (!image_param)
		return;

	gs_texrender_reset(s->texrender);
	if (gs_texrender_begin(s->texrender, s->width, s->height)) {
		struct vec4 clear_color = {0};
		gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
		gs_ortho(0.0f, (float)s->width, 0.0f, (float)s->height,
			 -100.0f, 100.0f);

		gs_blend_state_push();
		gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);

		gs_effect_set_texture(image_param, s->flake_tex);
		while (gs_effect_loop(def_effect, "Draw")) {
			for (int i = 0; i < s->count; i++) {
				const struct snowflake *p = &s->flakes[i];
				float diam = p->r * 2.0f;
				float scale = diam / (float)SNOW_TEX_SIZE;

				gs_matrix_push();
				gs_matrix_translate3f(p->x - p->r, p->y - p->r,
						      0.0f);
				gs_matrix_scale3f(scale, scale, 1.0f);
				gs_draw_sprite(s->flake_tex, 0, SNOW_TEX_SIZE,
					       SNOW_TEX_SIZE);
				gs_matrix_pop();
			}
		}

		gs_blend_state_pop();
		gs_texrender_end(s->texrender);
	}

	gs_texture_t *out_tex = gs_texrender_get_texture(s->texrender);
	if (!out_tex)
		return;

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);

	gs_effect_set_texture(image_param, out_tex);
	while (gs_effect_loop(def_effect, "Draw")) {
		gs_draw_sprite(out_tex, 0, s->width, s->height);
	}

	gs_blend_state_pop();
}

static uint32_t snow_get_width(void *data)
{
	struct snow_source *s = (struct snow_source *)data;
	return s->width;
}

static uint32_t snow_get_height(void *data)
{
	struct snow_source *s = (struct snow_source *)data;
	return s->height;
}

struct obs_source_info snow_source_info = {
	.id = "obs_snow_source",
	.type = OBS_SOURCE_TYPE_INPUT,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW,
	.get_name = snow_get_name,
	.create = snow_create,
	.destroy = snow_destroy,
	.get_defaults = snow_get_defaults,
	.get_properties = snow_get_properties,
	.update = snow_update,
	.video_tick = snow_video_tick,
	.video_render = snow_video_render,
	.get_width = snow_get_width,
	.get_height = snow_get_height,
	.icon_type = OBS_ICON_TYPE_COLOR,
};
