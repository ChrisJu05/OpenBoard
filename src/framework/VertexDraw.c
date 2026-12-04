/*
 * VertexDraw.c - Vertex Draw System (VDS)
 *
 * See VertexDraw.h for an overview of the layer / batch structure.
 */

#include "VertexDraw.h"

#define VDS_TAU			(2.0f * VDS_PI)
#define VDS_EPSILON		1e-5f
#define VDS_MIN_SEGMENTS	12	/* segments of a full, small circle */
#define VDS_MAX_SEGMENTS	128	/* segments of a full, large circle */
#define VDS_MITER_LIMIT		4.0f	/* max miter length / half thickness */

/* ========================================================================
 * Internal helpers
 */

static void VDS_mark_layer_dirty(struct VDS_layer *ptr_layer)
{
	if (ptr_layer && ptr_layer->ptr_system)
		ptr_layer->ptr_system->dirty = true;
}

static void VDS_mark_dirty(struct VDS_shape_batch *ptr_batch)
{
	VDS_mark_layer_dirty(ptr_batch->ptr_layer);
}

/* Capacity that holds at least needed elements, or -1 on overflow */
static int VDS_next_cap(int cap, int needed)
{
	if (needed <= cap)
		return cap;

	if (cap < VDS_DEFAULT_VERTS)
		cap = VDS_DEFAULT_VERTS;

	while (cap < needed) {
		if (cap > SDL_MAX_SINT32 / 2)
			return -1;
		cap *= 2;
	}
	return cap;
}

/*
 * Make room for nv more vertices and ni more indices. Returns the index of
 * the first new vertex, or -ENOMEM. Reserving space marks the batch dirty,
 * as geometry is about to be added.
 */
static int VDS_reserve(struct VDS_shape_batch *ptr_batch, int nv, int ni)
{
	SDL_Vertex *ptr_verts;
	int *ptr_indices;
	int vcap;
	int icap;

	vcap = VDS_next_cap(ptr_batch->vcap, ptr_batch->vcount + nv);
	icap = VDS_next_cap(ptr_batch->icap, ptr_batch->icount + ni);
	if (vcap < 0 || icap < 0)
		return -ENOMEM;

	if (vcap != ptr_batch->vcap) {
		ptr_verts = SDL_realloc(ptr_batch->ptr_verts,
					(size_t)vcap * sizeof(*ptr_verts));
		if (!ptr_verts)
			return -ENOMEM;
		ptr_batch->ptr_verts = ptr_verts;
		ptr_batch->vcap = vcap;
	}

	if (icap != ptr_batch->icap) {
		ptr_indices = SDL_realloc(ptr_batch->ptr_indices,
					  (size_t)icap * sizeof(*ptr_indices));
		if (!ptr_indices)
			return -ENOMEM;
		ptr_batch->ptr_indices = ptr_indices;
		ptr_batch->icap = icap;
	}

	VDS_mark_dirty(ptr_batch);
	return ptr_batch->vcount;
}

/* Append one vertex, returns its index. Space must be reserved. */
static inline int VDS_push_vert_uv(struct VDS_shape_batch *ptr_batch,
				   float x, float y, float u, float v,
				   SDL_FColor color)
{
	SDL_Vertex *ptr_vert = &ptr_batch->ptr_verts[ptr_batch->vcount];

	ptr_vert->position.x = x;
	ptr_vert->position.y = y;
	ptr_vert->color = color;
	ptr_vert->tex_coord.x = u;
	ptr_vert->tex_coord.y = v;
	return ptr_batch->vcount++;
}

static inline int VDS_push_vert(struct VDS_shape_batch *ptr_batch,
				float x, float y, SDL_FColor color)
{
	return VDS_push_vert_uv(ptr_batch, x, y, 0.0f, 0.0f, color);
}

static inline void VDS_push_tri(struct VDS_shape_batch *ptr_batch,
				int i0, int i1, int i2)
{
	int *ptr_idx = &ptr_batch->ptr_indices[ptr_batch->icount];

	ptr_idx[0] = i0;
	ptr_idx[1] = i1;
	ptr_idx[2] = i2;
	ptr_batch->icount += 3;
}

static inline void VDS_push_quad(struct VDS_shape_batch *ptr_batch,
				 int i0, int i1, int i2, int i3)
{
	VDS_push_tri(ptr_batch, i0, i1, i2);
	VDS_push_tri(ptr_batch, i2, i3, i0);
}

/* Unit vector of (x, y), or fallback if (x, y) is (nearly) zero */
static SDL_FPoint VDS_normalize(float x, float y, SDL_FPoint fallback)
{
	float len = SDL_sqrtf(x * x + y * y);
	SDL_FPoint n;

	if (len < VDS_EPSILON)
		return fallback;

	n.x = x / len;
	n.y = y / len;
	return n;
}

/* True if a and b (nearly) coincide */
static bool VDS_near(SDL_FPoint a, SDL_FPoint b)
{
	float dx = b.x - a.x;
	float dy = b.y - a.y;

	return dx * dx + dy * dy < VDS_EPSILON * VDS_EPSILON;
}

/* Unit vector from a to b, or fallback if a and b (nearly) coincide */
static SDL_FPoint VDS_dir(SDL_FPoint a, SDL_FPoint b, SDL_FPoint fallback)
{
	return VDS_normalize(b.x - a.x, b.y - a.y, fallback);
}

/* Point on a circle, angle counter clockwise, screen y pointing down */
static SDL_FPoint VDS_circle_point(SDL_FPoint center, float radius,
				   float angle)
{
	SDL_FPoint p;

	p.x = center.x + radius * SDL_cosf(angle);
	p.y = center.y - radius * SDL_sinf(angle);
	return p;
}

/* Forward tangent of VDS_circle_point() at angle */
static SDL_FPoint VDS_circle_tangent(float angle)
{
	SDL_FPoint t;

	t.x = -SDL_sinf(angle);
	t.y = -SDL_cosf(angle);
	return t;
}

/*
 * Number of segments for a circle part of the given radius and sweep. Big
 * circles get more segments than small ones so they stay smooth.
 */
static int VDS_segments(float radius, float sweep)
{
	float full = SDL_sqrtf(SDL_fabsf(radius)) * 4.0f;
	int segs;

	if (full < VDS_MIN_SEGMENTS)
		full = VDS_MIN_SEGMENTS;
	if (full > VDS_MAX_SEGMENTS)
		full = VDS_MAX_SEGMENTS;

	segs = (int)SDL_ceilf(full * sweep / VDS_TAU);
	return segs < 1 ? 1 : segs;
}

/* Counter clockwise sweep from start to end, in (0, 2 PI] or 0 */
static float VDS_sweep(float start_angle, float end_angle)
{
	float sweep = end_angle - start_angle;

	if (sweep >= VDS_TAU)
		return VDS_TAU;
	if (sweep < 0.0f)
		sweep = SDL_fmodf(sweep, VDS_TAU) + VDS_TAU;
	return sweep;
}

/* ========================================================================
 * Strip builder
 *
 * Thick strokes (lines, curves, arcs) are built from pairs of vertices: for
 * every sample point p with unit tangent t the vertices p + n * half (left)
 * and p - n * half (right) are emitted, with n = (-t.y, t.x). Pair i lives
 * at base + 2 * i (left) and base + 2 * i + 1 (right). Consecutive pairs
 * are joined with one quad, round caps are half circle fans that reuse the
 * end pair vertices, so no area is covered twice (correct with alpha).
 */

static int VDS_cap_segments(float half)
{
	return VDS_segments(half, VDS_PI);
}

static int VDS_strip_reserve(struct VDS_shape_batch *ptr_batch, int pairs,
			     bool closed, int caps, float half)
{
	int quads = closed ? pairs : pairs - 1;
	int cap_segs = caps ? VDS_cap_segments(half) : 0;

	/* every cap: centre + (cap_segs - 1) rim vertices, cap_segs tris */
	return VDS_reserve(ptr_batch, pairs * 2 + caps * cap_segs,
			   quads * 6 + caps * cap_segs * 3);
}

static void VDS_push_pair(struct VDS_shape_batch *ptr_batch, SDL_FPoint p,
			  SDL_FPoint t, float half, SDL_FColor color)
{
	float nx = -t.y * half;
	float ny = t.x * half;

	VDS_push_vert(ptr_batch, p.x + nx, p.y + ny, color);
	VDS_push_vert(ptr_batch, p.x - nx, p.y - ny, color);
}

static void VDS_link_strip(struct VDS_shape_batch *ptr_batch, int base,
			   int pairs, bool closed)
{
	int i;
	int left;

	for (i = 0; i < pairs - 1; i++) {
		left = base + 2 * i;
		VDS_push_quad(ptr_batch, left, left + 2, left + 3, left + 1);
	}

	if (closed) {
		left = base + 2 * (pairs - 1);
		VDS_push_quad(ptr_batch, left, base, base + 1, left + 1);
	}
}

/*
 * Round cap at pair (left vertex index pair). At the start of a strip the
 * cap bulges against the tangent, at the end along it.
 */
static void VDS_push_cap(struct VDS_shape_batch *ptr_batch, int pair,
			 SDL_FPoint p, SDL_FPoint t, float half, bool at_start,
			 SDL_FColor color)
{
	int segs = VDS_cap_segments(half);
	int idx_from = at_start ? pair + 1 : pair;
	int idx_to = at_start ? pair : pair + 1;
	SDL_FPoint dir = t;
	float nx;
	float ny;
	int center;
	int prev;
	int cur;
	int i;

	if (at_start) {
		dir.x = -t.x;
		dir.y = -t.y;
	}
	nx = -dir.y;
	ny = dir.x;

	/* rim goes from p + n * half over p + dir * half to p - n * half */
	center = VDS_push_vert(ptr_batch, p.x, p.y, color);
	prev = idx_from;
	for (i = 1; i < segs; i++) {
		float a = VDS_PI * (float)i / (float)segs;
		float cs = SDL_cosf(a);
		float sn = SDL_sinf(a);

		cur = VDS_push_vert(ptr_batch,
				    p.x + (nx * cs + dir.x * sn) * half,
				    p.y + (ny * cs + dir.y * sn) * half, color);
		VDS_push_tri(ptr_batch, center, prev, cur);
		prev = cur;
	}
	VDS_push_tri(ptr_batch, center, prev, idx_to);
}

/* Circle ring / arc stroke. Full sweeps become closed rings without caps. */
static int VDS_ring(struct VDS_shape_batch *ptr_batch, SDL_FPoint center,
		    float radius, float half, float start, float sweep,
		    enum VDS_cap cap, SDL_FColor color)
{
	bool closed = sweep >= VDS_TAU - VDS_EPSILON;
	bool caps = !closed && cap == VDS_CAP_ROUND;
	int segs = VDS_segments(radius + half, sweep);
	int pairs = closed ? segs : segs + 1;
	int base;
	int i;

	base = VDS_strip_reserve(ptr_batch, pairs, closed, caps ? 2 : 0, half);
	if (base < 0)
		return base;

	for (i = 0; i < pairs; i++) {
		float a = start + sweep * (float)i / (float)segs;

		VDS_push_pair(ptr_batch, VDS_circle_point(center, radius, a),
			      VDS_circle_tangent(a), half, color);
	}
	VDS_link_strip(ptr_batch, base, pairs, closed);

	if (caps) {
		float end = start + sweep;

		VDS_push_cap(ptr_batch, base,
			     VDS_circle_point(center, radius, start),
			     VDS_circle_tangent(start), half, true, color);
		VDS_push_cap(ptr_batch, base + 2 * (pairs - 1),
			     VDS_circle_point(center, radius, end),
			     VDS_circle_tangent(end), half, false, color);
	}
	return 0;
}

/* Filled circle sector as a triangle fan around the centre */
static int VDS_fan(struct VDS_shape_batch *ptr_batch, SDL_FPoint center,
		   float radius, float start, float sweep, SDL_FColor color)
{
	bool closed = sweep >= VDS_TAU - VDS_EPSILON;
	int segs = VDS_segments(radius, sweep);
	int rim = closed ? segs : segs + 1;
	SDL_FPoint p;
	int base;
	int next;
	int i;

	base = VDS_reserve(ptr_batch, rim + 1, segs * 3);
	if (base < 0)
		return base;

	VDS_push_vert(ptr_batch, center.x, center.y, color);
	for (i = 0; i < rim; i++) {
		p = VDS_circle_point(center, radius,
				     start + sweep * (float)i / (float)segs);
		VDS_push_vert(ptr_batch, p.x, p.y, color);
	}

	for (i = 0; i < segs; i++) {
		next = (closed && i == segs - 1) ? base + 1 : base + 2 + i;
		VDS_push_tri(ptr_batch, base, base + 1 + i, next);
	}
	return 0;
}

/*
 * Rounded rectangles are built from 4 corner arcs, counter clockwise from
 * the top right corner. Every corner contributes segs + 1 path points; a
 * radius below half a pixel gives sharp corners with one point each.
 */
static float VDS_round_rect_radius(SDL_FRect rect, float radius)
{
	float max_radius = SDL_min(rect.w, rect.h) * 0.5f;

	if (radius < 0.0f)
		return 0.0f;
	return SDL_min(radius, max_radius);
}

static int VDS_round_rect_segments(float radius)
{
	if (radius < 0.5f)
		return 0;
	return VDS_segments(radius, VDS_PI * 0.5f);
}

/* Path point @k (0..segs) of corner @corner (0..3) */
static SDL_FPoint VDS_round_rect_point(SDL_FRect rect, float radius,
				       int corner, int k, int segs)
{
	float angle = (float)corner * VDS_PI * 0.5f;
	SDL_FPoint center;

	if (segs > 0)
		angle += VDS_PI * 0.5f * (float)k / (float)segs;

	center.x = (corner == 0 || corner == 3) ?
		   rect.x + rect.w - radius : rect.x + radius;
	center.y = (corner < 2) ? rect.y + radius : rect.y + rect.h - radius;
	return VDS_circle_point(center, radius, angle);
}

/* Quadratic bezier stroke, ptr_ctrl holds the 3 control points */
static int VDS_bezier_strip(struct VDS_shape_batch *ptr_batch,
			    const SDL_FPoint *ptr_ctrl, float half,
			    bool cap_start, bool cap_end, SDL_FColor color)
{
	SDL_FPoint p0 = ptr_ctrl[0];
	SDL_FPoint p1 = ptr_ctrl[1];
	SDL_FPoint p2 = ptr_ctrl[2];
	SDL_FPoint fallback = { 1.0f, 0.0f };
	SDL_FPoint t_first = fallback;
	SDL_FPoint t_last = fallback;
	float approx_len;
	int segs;
	int base;
	int i;

	/* resolution from the length of the control polygon */
	approx_len = SDL_fabsf(p1.x - p0.x) + SDL_fabsf(p1.y - p0.y) +
		     SDL_fabsf(p2.x - p1.x) + SDL_fabsf(p2.y - p1.y);
	segs = (int)(approx_len / 8.0f);
	if (segs < 8)
		segs = 8;
	if (segs > 100)
		segs = 100;

	base = VDS_strip_reserve(ptr_batch, segs + 1, false,
				 (int)cap_start + (int)cap_end, half);
	if (base < 0)
		return base;

	/* tangent fallback for degenerate control points: the chord */
	fallback = VDS_dir(p0, p2, fallback);

	for (i = 0; i <= segs; i++) {
		float t = (float)i / (float)segs;
		float u = 1.0f - t;
		SDL_FPoint p;
		SDL_FPoint tan;

		/* B(t) = u^2 * P0 + 2ut * P1 + t^2 * P2 */
		p.x = u * u * p0.x + 2.0f * u * t * p1.x + t * t * p2.x;
		p.y = u * u * p0.y + 2.0f * u * t * p1.y + t * t * p2.y;

		/* B'(t) / 2 = u * (P1 - P0) + t * (P2 - P1) */
		tan = VDS_normalize(u * (p1.x - p0.x) + t * (p2.x - p1.x),
				    u * (p1.y - p0.y) + t * (p2.y - p1.y),
				    fallback);

		VDS_push_pair(ptr_batch, p, tan, half, color);
		if (i == 0)
			t_first = tan;
		t_last = tan;
	}
	VDS_link_strip(ptr_batch, base, segs + 1, false);

	if (cap_start)
		VDS_push_cap(ptr_batch, base, p0, t_first, half, true, color);
	if (cap_end)
		VDS_push_cap(ptr_batch, base + 2 * segs, p2, t_last, half,
			     false, color);
	return 0;
}

/* ========================================================================
 * System
 */

/**
 * VDS_system_create() - create an empty vertex draw system
 * @ptr_renderer: renderer used by VDS_system_render(), not owned
 *
 * Return: the new system or NULL on failure.
 */
struct VDS_system *VDS_system_create(SDL_Renderer *ptr_renderer)
{
	struct VDS_system *ptr_sys;

	if (!ptr_renderer)
		return NULL;

	ptr_sys = SDL_calloc(1, sizeof(*ptr_sys));
	if (!ptr_sys)
		return NULL;

	ptr_sys->ptr_renderer = ptr_renderer;
	ptr_sys->dirty = true;
	return ptr_sys;
}

/**
 * VDS_system_destroy() - destroy a system with all its layers and batches
 * @ptr_sys: system to destroy, may be NULL
 *
 * Renderer and textures are not owned by the system and are not destroyed.
 */
void VDS_system_destroy(struct VDS_system *ptr_sys)
{
	if (!ptr_sys)
		return;

	while (ptr_sys->ptr_layers)
		VDS_layer_destroy(ptr_sys->ptr_layers);

	SDL_free(ptr_sys);
}

/**
 * VDS_system_insert_layer() - insert a layer, sorted by its layer_id
 * @ptr_sys: system
 * @ptr_layer: layer that is not part of any system yet
 *
 * Return: 0, -EINVAL, -EBUSY if the layer already belongs to a system or
 * -EEXIST if the system already holds a layer with the same id.
 */
int VDS_system_insert_layer(struct VDS_system *ptr_sys,
			    struct VDS_layer *ptr_layer)
{
	struct VDS_layer *ptr_prev = NULL;
	struct VDS_layer *ptr_pos;

	if (!ptr_sys || !ptr_layer)
		return -EINVAL;
	if (ptr_layer->ptr_system)
		return -EBUSY;

	/* find the first layer with a higher id */
	for (ptr_pos = ptr_sys->ptr_layers; ptr_pos;
	     ptr_pos = ptr_pos->ptr_next) {
		if (ptr_pos->layer_id == ptr_layer->layer_id)
			return -EEXIST;
		if (ptr_pos->layer_id > ptr_layer->layer_id)
			break;
		ptr_prev = ptr_pos;
	}

	ptr_layer->ptr_prev = ptr_prev;
	ptr_layer->ptr_next = ptr_pos;
	if (ptr_prev)
		ptr_prev->ptr_next = ptr_layer;
	else
		ptr_sys->ptr_layers = ptr_layer;
	if (ptr_pos)
		ptr_pos->ptr_prev = ptr_layer;

	ptr_layer->ptr_system = ptr_sys;
	ptr_sys->dirty = true;
	return 0;
}

/**
 * VDS_system_find_layer() - look up a layer by id
 * @ptr_sys: system
 * @layer_id: id to look for
 *
 * Return: the layer or NULL if there is none with this id.
 */
struct VDS_layer *VDS_system_find_layer(struct VDS_system *ptr_sys,
					int layer_id)
{
	struct VDS_layer *ptr_layer;

	if (!ptr_sys)
		return NULL;

	for (ptr_layer = ptr_sys->ptr_layers; ptr_layer;
	     ptr_layer = ptr_layer->ptr_next) {
		if (ptr_layer->layer_id == layer_id)
			return ptr_layer;
		if (ptr_layer->layer_id > layer_id)
			break;
	}
	return NULL;
}

/**
 * VDS_system_is_dirty() - check if the output changed since the last render
 * @ptr_sys: system
 */
bool VDS_system_is_dirty(const struct VDS_system *ptr_sys)
{
	return ptr_sys && ptr_sys->dirty;
}

/**
 * VDS_system_render() - draw all visible layers into the current target
 * @ptr_sys: system
 *
 * Draws into whatever render target is currently set on the renderer. The
 * target is neither changed, cleared nor presented. Layers are drawn in
 * ascending layer_id order, the batches of a layer in list order, one
 * SDL_RenderGeometry() call per non empty batch.
 *
 * Untextured geometry uses the renderer draw blend mode, which defaults to
 * SDL_BLENDMODE_NONE. It is set to SDL_BLENDMODE_BLEND while rendering, so
 * alpha works, and restored afterwards. Textured batches use the blend mode
 * of their texture.
 *
 * Return: 0, -EINVAL or -EIO if at least one draw call failed.
 */
int VDS_system_render(struct VDS_system *ptr_sys)
{
	int ret;

	ret = VDS_system_render_range(ptr_sys, SDL_MIN_SINT32, SDL_MAX_SINT32);
	if (ret != -EINVAL)
		ptr_sys->dirty = false;
	return ret;
}

/**
 * VDS_system_render_range() - draw the visible layers of an id range
 * @ptr_sys: system
 * @min_layer_id: lowest layer id to draw
 * @max_layer_id: highest layer id to draw
 *
 * Like VDS_system_render(), but only draws the layers whose id lies in
 * [@min_layer_id, @max_layer_id]. Use it to draw other content between
 * layers, for example shapes below and above text. The dirty flag is not
 * changed.
 *
 * Return: 0, -EINVAL or -EIO if at least one draw call failed.
 */
int VDS_system_render_range(struct VDS_system *ptr_sys, int min_layer_id,
			    int max_layer_id)
{
	struct VDS_layer *ptr_layer;
	struct VDS_shape_batch *ptr_batch;
	SDL_BlendMode old_mode = SDL_BLENDMODE_NONE;
	int ret = 0;

	if (!ptr_sys || !ptr_sys->ptr_renderer)
		return -EINVAL;

	SDL_GetRenderDrawBlendMode(ptr_sys->ptr_renderer, &old_mode);
	SDL_SetRenderDrawBlendMode(ptr_sys->ptr_renderer, SDL_BLENDMODE_BLEND);

	for (ptr_layer = ptr_sys->ptr_layers; ptr_layer;
	     ptr_layer = ptr_layer->ptr_next) {
		/* the list is sorted, nothing in range follows */
		if (ptr_layer->layer_id > max_layer_id)
			break;
		if (!ptr_layer->visible || ptr_layer->layer_id < min_layer_id)
			continue;

		for (ptr_batch = ptr_layer->ptr_batches; ptr_batch;
		     ptr_batch = ptr_batch->ptr_next) {
			if (!ptr_batch->visible || !ptr_batch->icount)
				continue;

			if (!SDL_RenderGeometry(ptr_sys->ptr_renderer,
						ptr_batch->ptr_texture,
						ptr_batch->ptr_verts,
						ptr_batch->vcount,
						ptr_batch->ptr_indices,
						ptr_batch->icount))
				ret = -EIO;
		}
	}

	SDL_SetRenderDrawBlendMode(ptr_sys->ptr_renderer, old_mode);
	return ret;
}

/* ========================================================================
 * Layer
 */

/**
 * VDS_layer_create() - create an empty, visible layer
 * @layer_id: layer number, defines the draw order (low ids drawn first)
 *
 * Return: the new layer or NULL on failure.
 */
struct VDS_layer *VDS_layer_create(int layer_id)
{
	struct VDS_layer *ptr_layer;

	ptr_layer = SDL_calloc(1, sizeof(*ptr_layer));
	if (!ptr_layer)
		return NULL;

	ptr_layer->layer_id = layer_id;
	ptr_layer->visible = true;
	return ptr_layer;
}

/**
 * VDS_layer_destroy() - remove a layer from its system and destroy it
 * @ptr_layer: layer, may be NULL
 *
 * All batches of the layer are destroyed as well.
 */
void VDS_layer_destroy(struct VDS_layer *ptr_layer)
{
	if (!ptr_layer)
		return;

	VDS_layer_remove(ptr_layer);

	while (ptr_layer->ptr_batches)
		VDS_batch_destroy(ptr_layer->ptr_batches);

	SDL_free(ptr_layer);
}

/**
 * VDS_layer_remove() - unlink a layer from its system without destroying it
 * @ptr_layer: layer, may be NULL or unlinked
 */
void VDS_layer_remove(struct VDS_layer *ptr_layer)
{
	struct VDS_system *ptr_sys;

	if (!ptr_layer || !ptr_layer->ptr_system)
		return;

	ptr_sys = ptr_layer->ptr_system;

	if (ptr_layer->ptr_prev)
		ptr_layer->ptr_prev->ptr_next = ptr_layer->ptr_next;
	else
		ptr_sys->ptr_layers = ptr_layer->ptr_next;
	if (ptr_layer->ptr_next)
		ptr_layer->ptr_next->ptr_prev = ptr_layer->ptr_prev;

	ptr_layer->ptr_next = NULL;
	ptr_layer->ptr_prev = NULL;
	ptr_layer->ptr_system = NULL;
	ptr_sys->dirty = true;
}

/**
 * VDS_layer_insert_batch_after() - insert a batch behind another batch
 * @ptr_layer: layer
 * @ptr_pos: batch of @ptr_layer to insert after, NULL inserts at the front
 * @ptr_batch: batch that is not part of any layer yet
 *
 * Batches later in the list are drawn on top of earlier ones.
 *
 * Return: 0, -EINVAL, -EBUSY if the batch already belongs to a layer or
 * -EEXIST if the layer already holds a batch with the same id.
 */
int VDS_layer_insert_batch_after(struct VDS_layer *ptr_layer,
				 struct VDS_shape_batch *ptr_pos,
				 struct VDS_shape_batch *ptr_batch)
{
	struct VDS_shape_batch *ptr_next;

	if (!ptr_layer || !ptr_batch)
		return -EINVAL;
	if (ptr_pos && ptr_pos->ptr_layer != ptr_layer)
		return -EINVAL;
	if (ptr_batch->ptr_layer)
		return -EBUSY;
	if (VDS_layer_find_batch(ptr_layer, ptr_batch->batch_id))
		return -EEXIST;

	ptr_next = ptr_pos ? ptr_pos->ptr_next : ptr_layer->ptr_batches;

	ptr_batch->ptr_prev = ptr_pos;
	ptr_batch->ptr_next = ptr_next;
	if (ptr_pos)
		ptr_pos->ptr_next = ptr_batch;
	else
		ptr_layer->ptr_batches = ptr_batch;
	if (ptr_next)
		ptr_next->ptr_prev = ptr_batch;

	ptr_batch->ptr_layer = ptr_layer;
	VDS_mark_layer_dirty(ptr_layer);
	return 0;
}

/**
 * VDS_layer_add_batch() - append a batch, it is drawn on top of the others
 * @ptr_layer: layer
 * @ptr_batch: batch that is not part of any layer yet
 *
 * Return: see VDS_layer_insert_batch_after().
 */
int VDS_layer_add_batch(struct VDS_layer *ptr_layer,
			struct VDS_shape_batch *ptr_batch)
{
	struct VDS_shape_batch *ptr_tail = NULL;
	struct VDS_shape_batch *ptr_it;

	if (!ptr_layer)
		return -EINVAL;

	for (ptr_it = ptr_layer->ptr_batches; ptr_it; ptr_it = ptr_it->ptr_next)
		ptr_tail = ptr_it;

	return VDS_layer_insert_batch_after(ptr_layer, ptr_tail, ptr_batch);
}

/**
 * VDS_layer_find_batch() - look up a batch by id
 * @ptr_layer: layer
 * @batch_id: id to look for
 *
 * Return: the batch or NULL if there is none with this id.
 */
struct VDS_shape_batch *VDS_layer_find_batch(struct VDS_layer *ptr_layer,
					     int batch_id)
{
	struct VDS_shape_batch *ptr_batch;

	if (!ptr_layer)
		return NULL;

	for (ptr_batch = ptr_layer->ptr_batches; ptr_batch;
	     ptr_batch = ptr_batch->ptr_next) {
		if (ptr_batch->batch_id == batch_id)
			return ptr_batch;
	}
	return NULL;
}

/**
 * VDS_layer_clear() - clear the geometry of all batches of a layer
 * @ptr_layer: layer, may be NULL
 */
void VDS_layer_clear(struct VDS_layer *ptr_layer)
{
	struct VDS_shape_batch *ptr_batch;

	if (!ptr_layer)
		return;

	for (ptr_batch = ptr_layer->ptr_batches; ptr_batch;
	     ptr_batch = ptr_batch->ptr_next)
		VDS_batch_clear(ptr_batch);
}

/**
 * VDS_layer_set_visible() - show or hide a whole layer
 * @ptr_layer: layer, may be NULL
 * @visible: new visibility
 */
void VDS_layer_set_visible(struct VDS_layer *ptr_layer, bool visible)
{
	if (!ptr_layer || ptr_layer->visible == visible)
		return;

	ptr_layer->visible = visible;
	VDS_mark_layer_dirty(ptr_layer);
}

/* ========================================================================
 * Batch
 */

/**
 * VDS_batch_create() - create an empty, visible batch
 * @batch_id: id of the batch inside its layer
 * @initial_verts: vertices to preallocate, 0 allocates on first use
 *
 * Return: the new batch or NULL on failure.
 */
struct VDS_shape_batch *VDS_batch_create(int batch_id, int initial_verts)
{
	struct VDS_shape_batch *ptr_batch;

	ptr_batch = SDL_calloc(1, sizeof(*ptr_batch));
	if (!ptr_batch)
		return NULL;

	ptr_batch->batch_id = batch_id;
	ptr_batch->visible = true;

	if (initial_verts > 0 &&
	    VDS_reserve(ptr_batch, initial_verts, initial_verts * 3 / 2) < 0)
		goto err_free;

	return ptr_batch;

err_free:
	SDL_free(ptr_batch->ptr_verts);
	SDL_free(ptr_batch);
	return NULL;
}

/**
 * VDS_batch_destroy() - remove a batch from its layer and destroy it
 * @ptr_batch: batch, may be NULL
 *
 * The texture of the batch is not owned and is not destroyed.
 */
void VDS_batch_destroy(struct VDS_shape_batch *ptr_batch)
{
	if (!ptr_batch)
		return;

	VDS_batch_remove(ptr_batch);
	SDL_free(ptr_batch->ptr_verts);
	SDL_free(ptr_batch->ptr_indices);
	SDL_free(ptr_batch);
}

/**
 * VDS_batch_remove() - unlink a batch from its layer without destroying it
 * @ptr_batch: batch, may be NULL or unlinked
 */
void VDS_batch_remove(struct VDS_shape_batch *ptr_batch)
{
	struct VDS_layer *ptr_layer;

	if (!ptr_batch || !ptr_batch->ptr_layer)
		return;

	ptr_layer = ptr_batch->ptr_layer;

	if (ptr_batch->ptr_prev)
		ptr_batch->ptr_prev->ptr_next = ptr_batch->ptr_next;
	else
		ptr_layer->ptr_batches = ptr_batch->ptr_next;
	if (ptr_batch->ptr_next)
		ptr_batch->ptr_next->ptr_prev = ptr_batch->ptr_prev;

	ptr_batch->ptr_next = NULL;
	ptr_batch->ptr_prev = NULL;
	ptr_batch->ptr_layer = NULL;
	VDS_mark_layer_dirty(ptr_layer);
}

/**
 * VDS_batch_clear() - drop all geometry of a batch, memory is kept
 * @ptr_batch: batch, may be NULL
 */
void VDS_batch_clear(struct VDS_shape_batch *ptr_batch)
{
	if (!ptr_batch)
		return;

	if (ptr_batch->icount)
		VDS_mark_dirty(ptr_batch);

	ptr_batch->vcount = 0;
	ptr_batch->icount = 0;
}

/**
 * VDS_batch_set_texture() - set the texture used by the batch
 * @ptr_batch: batch, may be NULL
 * @ptr_texture: texture, NULL for solid colour shapes
 *
 * The texture applies to all geometry of the batch. Untextured shapes have
 * the texture coordinate (0, 0), so keep them in batches without texture.
 */
void VDS_batch_set_texture(struct VDS_shape_batch *ptr_batch,
			   SDL_Texture *ptr_texture)
{
	if (!ptr_batch || ptr_batch->ptr_texture == ptr_texture)
		return;

	ptr_batch->ptr_texture = ptr_texture;
	VDS_mark_dirty(ptr_batch);
}

/**
 * VDS_batch_set_visible() - show or hide a batch
 * @ptr_batch: batch, may be NULL
 * @visible: new visibility
 */
void VDS_batch_set_visible(struct VDS_shape_batch *ptr_batch, bool visible)
{
	if (!ptr_batch || ptr_batch->visible == visible)
		return;

	ptr_batch->visible = visible;
	VDS_mark_dirty(ptr_batch);
}

/* ========================================================================
 * Filled shapes
 */

/**
 * VDS_draw_triangle() - filled triangle
 */
int VDS_draw_triangle(struct VDS_shape_batch *ptr_batch, SDL_FPoint p0,
		      SDL_FPoint p1, SDL_FPoint p2, SDL_FColor color)
{
	int base;

	if (!ptr_batch)
		return -EINVAL;

	base = VDS_reserve(ptr_batch, 3, 3);
	if (base < 0)
		return base;

	VDS_push_vert(ptr_batch, p0.x, p0.y, color);
	VDS_push_vert(ptr_batch, p1.x, p1.y, color);
	VDS_push_vert(ptr_batch, p2.x, p2.y, color);
	VDS_push_tri(ptr_batch, base, base + 1, base + 2);
	return 0;
}

/**
 * VDS_draw_rect_filled() - filled axis aligned rectangle
 */
int VDS_draw_rect_filled(struct VDS_shape_batch *ptr_batch, SDL_FRect rect,
			 SDL_FColor color)
{
	SDL_FRect uv = { 0.0f, 0.0f, 0.0f, 0.0f };

	return VDS_draw_rect_textured(ptr_batch, rect, uv, color);
}

/**
 * VDS_draw_rect_textured() - rectangle showing a part of the batch texture
 * @ptr_batch: batch, its texture is set with VDS_batch_set_texture()
 * @rect: destination rectangle in pixels
 * @uv: source area in normalized texture coordinates (0..1)
 * @color: colour the texture is modulated with
 */
int VDS_draw_rect_textured(struct VDS_shape_batch *ptr_batch, SDL_FRect rect,
			   SDL_FRect uv, SDL_FColor color)
{
	float x1 = rect.x + rect.w;
	float y1 = rect.y + rect.h;
	float u1 = uv.x + uv.w;
	float v1 = uv.y + uv.h;
	int base;

	if (!ptr_batch)
		return -EINVAL;

	base = VDS_reserve(ptr_batch, 4, 6);
	if (base < 0)
		return base;

	VDS_push_vert_uv(ptr_batch, rect.x, rect.y, uv.x, uv.y, color);
	VDS_push_vert_uv(ptr_batch, x1, rect.y, u1, uv.y, color);
	VDS_push_vert_uv(ptr_batch, x1, y1, u1, v1, color);
	VDS_push_vert_uv(ptr_batch, rect.x, y1, uv.x, v1, color);
	VDS_push_quad(ptr_batch, base, base + 1, base + 2, base + 3);
	return 0;
}

/**
 * VDS_draw_polygon_filled() - filled convex polygon (triangle fan)
 * @ptr_points: corner points in order, at least 3
 * @count: number of points
 */
int VDS_draw_polygon_filled(struct VDS_shape_batch *ptr_batch,
			    const SDL_FPoint *ptr_points, int count,
			    SDL_FColor color)
{
	int base;
	int i;

	if (!ptr_batch || !ptr_points || count < 3)
		return -EINVAL;

	base = VDS_reserve(ptr_batch, count, (count - 2) * 3);
	if (base < 0)
		return base;

	for (i = 0; i < count; i++)
		VDS_push_vert(ptr_batch, ptr_points[i].x, ptr_points[i].y,
			      color);
	for (i = 1; i < count - 1; i++)
		VDS_push_tri(ptr_batch, base, base + i, base + i + 1);
	return 0;
}

/**
 * VDS_draw_round_rect_filled() - filled rectangle with rounded corners
 * @rect: outer bounds of the rectangle
 * @radius: corner radius, limited to half of the shorter side; 0 gives
 *	    sharp corners
 *
 * The shape is one convex triangle fan, so no area is covered twice.
 */
int VDS_draw_round_rect_filled(struct VDS_shape_batch *ptr_batch,
			       SDL_FRect rect, float radius, SDL_FColor color)
{
	int segs;
	int rim;
	int base;
	int corner;
	int k;
	int i;

	if (!ptr_batch || rect.w <= 0.0f || rect.h <= 0.0f)
		return -EINVAL;

	radius = VDS_round_rect_radius(rect, radius);
	segs = VDS_round_rect_segments(radius);
	rim = 4 * (segs + 1);

	base = VDS_reserve(ptr_batch, rim + 1, rim * 3);
	if (base < 0)
		return base;

	VDS_push_vert(ptr_batch, rect.x + rect.w * 0.5f,
		      rect.y + rect.h * 0.5f, color);
	for (corner = 0; corner < 4; corner++) {
		for (k = 0; k <= segs; k++) {
			SDL_FPoint p = VDS_round_rect_point(rect, radius,
							    corner, k, segs);

			VDS_push_vert(ptr_batch, p.x, p.y, color);
		}
	}

	for (i = 0; i < rim; i++)
		VDS_push_tri(ptr_batch, base, base + 1 + i,
			     base + 1 + (i + 1) % rim);
	return 0;
}

/**
 * VDS_draw_circle_filled() - filled circle
 */
int VDS_draw_circle_filled(struct VDS_shape_batch *ptr_batch,
			   SDL_FPoint center, float radius, SDL_FColor color)
{
	if (!ptr_batch || radius <= 0.0f)
		return -EINVAL;

	return VDS_fan(ptr_batch, center, radius, 0.0f, VDS_TAU, color);
}

/**
 * VDS_draw_sector_filled() - filled circle sector ("pie slice")
 * @start_angle: start angle in radians
 * @end_angle: end angle in radians, the sector runs counter clockwise from
 *	       start to end and wraps around if end is less than start
 *
 * A quarter q (1..4, counter clockwise starting top right) is the sector
 * from (q - 1) * VDS_PI / 2 to q * VDS_PI / 2.
 */
int VDS_draw_sector_filled(struct VDS_shape_batch *ptr_batch,
			   SDL_FPoint center, float radius, float start_angle,
			   float end_angle, SDL_FColor color)
{
	float sweep = VDS_sweep(start_angle, end_angle);

	if (!ptr_batch || radius <= 0.0f)
		return -EINVAL;
	if (sweep < VDS_EPSILON)
		return 0;

	return VDS_fan(ptr_batch, center, radius, start_angle, sweep, color);
}

/**
 * VDS_draw_teardrop() - smooth bridge from a big circle to a small circle
 * @start: centre of the first circle
 * @start_radius: radius of the first circle
 * @end: centre of the second circle
 * @end_radius: radius of the second circle
 *
 * Fills the area between the two circles that is bounded by two concave
 * arcs touching both circles, so a circle blobs out of another circle. The
 * two circles themselves are not drawn. If both radii are equal the bridge
 * is the rectangle between the outer tangents.
 *
 * Return: 0, -EINVAL if no bridge exists (e.g. one circle inside the
 * other) or -ENOMEM.
 */
int VDS_draw_teardrop(struct VDS_shape_batch *ptr_batch, SDL_FPoint start,
		      float start_radius, SDL_FPoint end, float end_radius,
		      SDL_FColor color)
{
	SDL_FPoint ca;
	SDL_FPoint cb;
	SDL_FPoint p;
	SDL_FPoint q;
	float dx;
	float dy;
	float len;
	float nx;
	float ny;
	float radius;
	int segs;
	int base;
	int idx;
	int i;

	if (!ptr_batch || start_radius < 0.0f || end_radius < 0.0f)
		return -EINVAL;

	/* the construction expects the bigger circle at the start */
	if (start_radius < end_radius) {
		SDL_FPoint tmp_p = start;
		float tmp_r = start_radius;

		start = end;
		start_radius = end_radius;
		end = tmp_p;
		end_radius = tmp_r;
	}

	dx = end.x - start.x;
	dy = end.y - start.y;
	len = SDL_sqrtf(dx * dx + dy * dy);
	if (len < VDS_EPSILON)
		return -EINVAL;

	/* unit normal of the connection line */
	nx = -dy / len;
	ny = dx / len;

	if (start_radius - end_radius < VDS_EPSILON) {
		base = VDS_reserve(ptr_batch, 4, 6);
		if (base < 0)
			return base;

		VDS_push_vert(ptr_batch, start.x + nx * start_radius,
			      start.y + ny * start_radius, color);
		VDS_push_vert(ptr_batch, end.x + nx * end_radius,
			      end.y + ny * end_radius, color);
		VDS_push_vert(ptr_batch, end.x - nx * end_radius,
			      end.y - ny * end_radius, color);
		VDS_push_vert(ptr_batch, start.x - nx * start_radius,
			      start.y - ny * start_radius, color);
		VDS_push_quad(ptr_batch, base, base + 1, base + 2, base + 3);
		return 0;
	}

	/*
	 * Radius of the two outer circles that touch both circles and whose
	 * centres lie on the normal through the end point:
	 * (R + r_s)^2 = len^2 + (R + r_e)^2
	 */
	radius = (len * len + end_radius * end_radius -
		  start_radius * start_radius) /
		 (2.0f * (start_radius - end_radius));
	if (radius <= 0.0f)
		return -EINVAL;

	ca.x = end.x + nx * (radius + end_radius);
	ca.y = end.y + ny * (radius + end_radius);
	cb.x = end.x - nx * (radius + end_radius);
	cb.y = end.y - ny * (radius + end_radius);

	segs = (int)(len / 4.0f);
	if (segs < 4)
		segs = 4;
	if (segs > 128)
		segs = 128;

	/*
	 * For every point p on the connection line emit p and the points
	 * where the lines from p to ca and cb cross the outer circles. Rows
	 * of 3 vertices: axis, side a, side b.
	 */
	base = VDS_reserve(ptr_batch, (segs + 1) * 3, segs * 12);
	if (base < 0)
		return base;

	for (i = 0; i <= segs; i++) {
		float t = (float)i / (float)segs;

		p.x = VDS_lerp(t, start.x, end.x);
		p.y = VDS_lerp(t, start.y, end.y);
		VDS_push_vert(ptr_batch, p.x, p.y, color);

		q = VDS_line_offset_point(p, ca, radius);
		VDS_push_vert(ptr_batch, q.x, q.y, color);

		q = VDS_line_offset_point(p, cb, radius);
		VDS_push_vert(ptr_batch, q.x, q.y, color);
	}

	for (i = 0; i < segs; i++) {
		idx = base + 3 * i;
		VDS_push_quad(ptr_batch, idx, idx + 1, idx + 4, idx + 3);
		VDS_push_quad(ptr_batch, idx, idx + 3, idx + 5, idx + 2);
	}
	return 0;
}

/* ========================================================================
 * Strokes
 */

/**
 * VDS_draw_rect_outline() - rectangle outline, drawn inside of @rect
 */
int VDS_draw_rect_outline(struct VDS_shape_batch *ptr_batch, SDL_FRect rect,
			  float thickness, SDL_FColor color)
{
	float x0 = rect.x;
	float y0 = rect.y;
	float x1 = rect.x + rect.w;
	float y1 = rect.y + rect.h;
	float t = thickness;
	int base;
	int i;

	if (!ptr_batch || thickness <= 0.0f)
		return -EINVAL;

	/* outer corners 0..3, inner corners 4..7, joined by 4 quads */
	base = VDS_reserve(ptr_batch, 8, 24);
	if (base < 0)
		return base;

	VDS_push_vert(ptr_batch, x0, y0, color);
	VDS_push_vert(ptr_batch, x1, y0, color);
	VDS_push_vert(ptr_batch, x1, y1, color);
	VDS_push_vert(ptr_batch, x0, y1, color);
	VDS_push_vert(ptr_batch, x0 + t, y0 + t, color);
	VDS_push_vert(ptr_batch, x1 - t, y0 + t, color);
	VDS_push_vert(ptr_batch, x1 - t, y1 - t, color);
	VDS_push_vert(ptr_batch, x0 + t, y1 - t, color);

	for (i = 0; i < 4; i++) {
		int j = (i + 1) % 4;

		VDS_push_quad(ptr_batch, base + i, base + j, base + 4 + j,
			      base + 4 + i);
	}
	return 0;
}

/**
 * VDS_draw_round_rect_outline() - outline of a rectangle with round corners
 * @rect: outer bounds, the outline is drawn inside of @rect
 * @radius: outer corner radius, limited to half of the shorter side
 * @thickness: line thickness; if it fills the whole rectangle, the
 *	       rectangle is drawn filled
 */
int VDS_draw_round_rect_outline(struct VDS_shape_batch *ptr_batch,
				SDL_FRect rect, float radius, float thickness,
				SDL_FColor color)
{
	SDL_FRect inner;
	SDL_FPoint p;
	float inner_radius;
	int pairs;
	int segs;
	int base;
	int corner;
	int k;
	int i;

	if (!ptr_batch || rect.w <= 0.0f || rect.h <= 0.0f ||
	    thickness <= 0.0f)
		return -EINVAL;

	if (thickness * 2.0f >= SDL_min(rect.w, rect.h))
		return VDS_draw_round_rect_filled(ptr_batch, rect, radius,
						  color);

	radius = VDS_round_rect_radius(rect, radius);
	inner_radius = SDL_max(radius - thickness, 0.0f);
	inner.x = rect.x + thickness;
	inner.y = rect.y + thickness;
	inner.w = rect.w - 2.0f * thickness;
	inner.h = rect.h - 2.0f * thickness;

	/* one outer and one inner vertex per path point, as a closed strip */
	segs = VDS_round_rect_segments(radius);
	pairs = 4 * (segs + 1);
	base = VDS_reserve(ptr_batch, pairs * 2, pairs * 6);
	if (base < 0)
		return base;

	for (corner = 0; corner < 4; corner++) {
		for (k = 0; k <= segs; k++) {
			p = VDS_round_rect_point(rect, radius, corner, k,
						 segs);
			VDS_push_vert(ptr_batch, p.x, p.y, color);
			p = VDS_round_rect_point(inner, inner_radius, corner,
						 k, segs);
			VDS_push_vert(ptr_batch, p.x, p.y, color);
		}
	}

	for (i = 0; i < pairs; i++) {
		int a = base + 2 * i;
		int b = base + 2 * ((i + 1) % pairs);

		VDS_push_quad(ptr_batch, a, b, b + 1, a + 1);
	}
	return 0;
}

/**
 * VDS_draw_circle_outline() - circle outline centred on @radius
 */
int VDS_draw_circle_outline(struct VDS_shape_batch *ptr_batch,
			    SDL_FPoint center, float radius, float thickness,
			    SDL_FColor color)
{
	if (!ptr_batch || radius <= 0.0f || thickness <= 0.0f)
		return -EINVAL;

	return VDS_ring(ptr_batch, center, radius, thickness * 0.5f, 0.0f,
			VDS_TAU, VDS_CAP_BUTT, color);
}

/**
 * VDS_draw_line() - thick line from @p0 to @p1
 * @cap: VDS_CAP_ROUND gives rounded ends, a zero length round line is a dot
 */
int VDS_draw_line(struct VDS_shape_batch *ptr_batch, SDL_FPoint p0,
		  SDL_FPoint p1, float thickness, enum VDS_cap cap,
		  SDL_FColor color)
{
	SDL_FPoint points[2] = { p0, p1 };

	return VDS_draw_polyline(ptr_batch, points, 2, thickness, cap, color);
}

/**
 * VDS_draw_polyline() - connected thick line segments with mitered joins
 * @ptr_points: points of the line, at least 2
 * @count: number of points
 *
 * Points that repeat the previous point are skipped. If all points are
 * equal, a round line is a dot and a butt line draws nothing.
 */
int VDS_draw_polyline(struct VDS_shape_batch *ptr_batch,
		      const SDL_FPoint *ptr_points, int count, float thickness,
		      enum VDS_cap cap, SDL_FColor color)
{
	bool round = cap == VDS_CAP_ROUND;
	float half = thickness * 0.5f;
	SDL_FPoint t_in = { 1.0f, 0.0f };
	SDL_FPoint t_first = t_in;
	SDL_FPoint t_out;
	SDL_FPoint t;
	float scale;
	float d;
	int pairs;
	int last;
	int next;
	int base;
	int i;

	if (!ptr_batch || !ptr_points || count < 2 || thickness <= 0.0f)
		return -EINVAL;

	/* count the points that differ from the previous kept point */
	pairs = 1;
	last = 0;
	for (i = 1; i < count; i++) {
		if (!VDS_near(ptr_points[i], ptr_points[last])) {
			pairs++;
			last = i;
		}
	}
	if (pairs < 2)
		return round ? VDS_draw_circle_filled(ptr_batch, ptr_points[0],
						      half, color) : 0;

	base = VDS_strip_reserve(ptr_batch, pairs, false, round ? 2 : 0, half);
	if (base < 0)
		return base;

	for (i = 0; i < count; i = next) {
		/* next kept point */
		next = i + 1;
		while (next < count &&
		       VDS_near(ptr_points[next], ptr_points[i]))
			next++;

		t_out = t_in;
		if (next < count)
			t_out = VDS_dir(ptr_points[i], ptr_points[next], t_in);
		if (i == 0) {
			t_in = t_out;
			t_first = t_out;
		}

		/* miter: average tangent, widened so the edges stay parallel */
		t = VDS_normalize(t_in.x + t_out.x, t_in.y + t_out.y, t_in);
		d = t.x * t_in.x + t.y * t_in.y;
		scale = d > 1.0f / VDS_MITER_LIMIT ? 1.0f / d : VDS_MITER_LIMIT;

		VDS_push_pair(ptr_batch, ptr_points[i], t, half * scale, color);
		t_in = t_out;
		last = i;
	}
	VDS_link_strip(ptr_batch, base, pairs, false);

	if (round) {
		VDS_push_cap(ptr_batch, base, ptr_points[0], t_first, half,
			     true, color);
		VDS_push_cap(ptr_batch, base + 2 * (pairs - 1),
			     ptr_points[last], t_in, half, false, color);
	}
	return 0;
}

/**
 * VDS_draw_bezier() - thick quadratic bezier curve
 * @p0: start point
 * @p1: control point
 * @p2: end point
 */
int VDS_draw_bezier(struct VDS_shape_batch *ptr_batch, SDL_FPoint p0,
		    SDL_FPoint p1, SDL_FPoint p2, float thickness,
		    enum VDS_cap cap, SDL_FColor color)
{
	SDL_FPoint ctrl[3] = { p0, p1, p2 };
	bool round = cap == VDS_CAP_ROUND;

	if (!ptr_batch || thickness <= 0.0f)
		return -EINVAL;

	return VDS_bezier_strip(ptr_batch, ctrl, thickness * 0.5f, round,
				round, color);
}

/**
 * VDS_draw_spline() - two smoothly connected quadratic bezier curves
 * @ptr_points: 4 points: start, control point, mid point, end point
 *
 * The control point of the second curve is the first control point
 * mirrored at the mid point, so the curve has no kink at the mid point.
 */
int VDS_draw_spline(struct VDS_shape_batch *ptr_batch,
		    const SDL_FPoint *ptr_points, float thickness,
		    enum VDS_cap cap, SDL_FColor color)
{
	bool round = cap == VDS_CAP_ROUND;
	float half = thickness * 0.5f;
	SDL_FPoint first[3];
	SDL_FPoint second[3];
	int ret;

	if (!ptr_batch || !ptr_points || thickness <= 0.0f)
		return -EINVAL;

	first[0] = ptr_points[0];
	first[1] = ptr_points[1];
	first[2] = ptr_points[2];

	second[0] = ptr_points[2];
	second[1].x = VDS_mirror(ptr_points[1].x, ptr_points[2].x);
	second[1].y = VDS_mirror(ptr_points[1].y, ptr_points[2].y);
	second[2] = ptr_points[3];

	ret = VDS_bezier_strip(ptr_batch, first, half, round, false, color);
	if (ret)
		return ret;

	return VDS_bezier_strip(ptr_batch, second, half, false, round, color);
}

/**
 * VDS_draw_arc() - thick circle section
 * @start_angle: start angle in radians
 * @end_angle: end angle in radians, the arc runs counter clockwise from
 *	       start to end and wraps around if end is less than start
 *
 * A quarter outline q (1..4) is the arc from (q - 1) * VDS_PI / 2 to
 * q * VDS_PI / 2.
 */
int VDS_draw_arc(struct VDS_shape_batch *ptr_batch, SDL_FPoint center,
		 float radius, float start_angle, float end_angle,
		 float thickness, enum VDS_cap cap, SDL_FColor color)
{
	float sweep = VDS_sweep(start_angle, end_angle);

	if (!ptr_batch || radius <= 0.0f || thickness <= 0.0f)
		return -EINVAL;
	if (sweep < VDS_EPSILON)
		return 0;

	return VDS_ring(ptr_batch, center, radius, thickness * 0.5f,
			start_angle, sweep, cap, color);
}

/* ------------------------------------------------------------------------
 * Ellipses (added for OpenBoard)
 */

/**
 * VDS_draw_ellipse_filled() - filled axis aligned ellipse
 * @center: centre of the ellipse
 * @rx: horizontal radius
 * @ry: vertical radius
 */
int VDS_draw_ellipse_filled(struct VDS_shape_batch *ptr_batch,
			    SDL_FPoint center, float rx, float ry,
			    SDL_FColor color)
{
	int segs;
	int base;
	int ret;
	int i;

	if (!ptr_batch || rx <= 0.0f || ry <= 0.0f)
		return -EINVAL;

	segs = VDS_segments(rx > ry ? rx : ry, VDS_TAU);
	ret = VDS_reserve(ptr_batch, segs + 1, segs * 3);
	if (ret < 0)
		return ret;

	base = VDS_push_vert(ptr_batch, center.x, center.y, color);
	for (i = 0; i < segs; i++) {
		float a = VDS_TAU * (float)i / (float)segs;

		VDS_push_vert(ptr_batch, center.x + SDL_cosf(a) * rx,
			      center.y + SDL_sinf(a) * ry, color);
	}
	for (i = 0; i < segs; i++)
		VDS_push_tri(ptr_batch, base, base + 1 + i,
			     base + 1 + (i + 1) % segs);
	return 0;
}

/**
 * VDS_draw_ellipse_outline() - outline of an axis aligned ellipse
 * @center: centre of the ellipse
 * @rx: horizontal radius (centre of the stroke)
 * @ry: vertical radius (centre of the stroke)
 * @thickness: stroke width
 */
int VDS_draw_ellipse_outline(struct VDS_shape_batch *ptr_batch,
			     SDL_FPoint center, float rx, float ry,
			     float thickness, SDL_FColor color)
{
	float half = thickness * 0.5f;
	int segs;
	int base;
	int ret;
	int i;

	if (!ptr_batch || rx <= 0.0f || ry <= 0.0f || thickness <= 0.0f)
		return -EINVAL;

	segs = VDS_segments((rx > ry ? rx : ry) + half, VDS_TAU);
	ret = VDS_reserve(ptr_batch, segs * 2, segs * 6);
	if (ret < 0)
		return ret;

	base = ptr_batch->vcount;
	for (i = 0; i < segs; i++) {
		float a = VDS_TAU * (float)i / (float)segs;
		float c = SDL_cosf(a);
		float s = SDL_sinf(a);
		SDL_FPoint p = { center.x + c * rx, center.y + s * ry };
		/* normal of the ellipse at p */
		SDL_FPoint n = VDS_normalize(c * ry, s * rx,
					     (SDL_FPoint){ c, s });

		VDS_push_vert(ptr_batch, p.x - n.x * half, p.y - n.y * half,
			      color);
		VDS_push_vert(ptr_batch, p.x + n.x * half, p.y + n.y * half,
			      color);
	}
	for (i = 0; i < segs; i++) {
		int j = (i + 1) % segs;

		VDS_push_quad(ptr_batch, base + 2 * i, base + 2 * i + 1,
			      base + 2 * j + 1, base + 2 * j);
	}
	return 0;
}

