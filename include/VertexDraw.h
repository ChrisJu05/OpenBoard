/*
 * VertexDraw.h - Vertex Draw System (VDS)
 *
 * Vertex Draw is a drawing system for SDL3 applications that uses vertex
 * buffers (SDL_RenderGeometry) to draw shapes and primitives.
 *
 * The system uses a layer structure. Draw calls append vertices to the
 * buffers of a batch and every layer holds a list of batches. When the
 * system is rendered, the layers are drawn in ascending layer_id order into
 * the render target that is currently set on the renderer (normally a
 * target texture). Inside a layer the batches are drawn in list order and
 * every batch is exactly one SDL_RenderGeometry() call.
 *
 * Batches are retained: their geometry stays valid until the batch is
 * cleared. Parts of a UI that change often get their own batch, which is
 * cleared and rebuilt when needed, while static parts are built only once.
 * Any change marks the system dirty, so the target texture only has to be
 * redrawn when VDS_system_is_dirty() returns true.
 *
 * Coordinates are in pixels of the render target. Angles are in radians,
 * counter clockwise, with 0 pointing to the right (+x) and VDS_PI / 2
 * pointing up on the screen.
 *
 * All functions and structures carry the VDS prefix (Vertex Draw System).
 * Functions that perform an action return 0 on success or a negative errno
 * value (-EINVAL, -ENOMEM, ...) on failure.
 */

#ifndef VERTEXDRAW_HEADER_GUARD
#define VERTEXDRAW_HEADER_GUARD

#include <errno.h>

#include <SDL3/SDL.h>

/* Standard buffer size: vertices a batch grows to on its first use */
#define VDS_DEFAULT_VERTS	256

#define VDS_PI			3.14159265358979323846f

/* End style of open strokes (lines, curves, arcs) */
enum VDS_cap {
	VDS_CAP_BUTT,		/* flat end exactly at the end point */
	VDS_CAP_ROUND,		/* half circle beyond the end point */
};

/* Structure holding one batch: one texture, one draw call */
struct VDS_shape_batch {
	/* ID for identifying a batch inside its layer */
	int batch_id;
	bool visible;

	/* Texture for textured rects, NULL = solid colour shapes */
	SDL_Texture *ptr_texture;

	/* Vertex and index data */
	SDL_Vertex *ptr_verts;
	int vcount;
	int vcap;

	int *ptr_indices;
	int icount;
	int icap;

	/* Owning layer, NULL while the batch is not in a layer */
	struct VDS_layer *ptr_layer;

	/* Batch list component */
	struct VDS_shape_batch *ptr_next;
	struct VDS_shape_batch *ptr_prev;
};

/* Root structure of one layer of the UI */
struct VDS_layer {
	/* ID for identifying the layer (is the layer number / draw order) */
	int layer_id;
	bool visible;

	/* Batch list head, drawn front to back in list order */
	struct VDS_shape_batch *ptr_batches;

	/* Owning system, NULL while the layer is not in a system */
	struct VDS_system *ptr_system;

	/* Layer list component */
	struct VDS_layer *ptr_next;
	struct VDS_layer *ptr_prev;
};

/* Root structure that holds the layers */
struct VDS_system {
	SDL_Renderer *ptr_renderer;

	/* Layer list head, sorted by ascending layer_id */
	struct VDS_layer *ptr_layers;

	/* Set by every change, cleared by VDS_system_render() */
	bool dirty;
};

/* ------------------------------------------------------------------------
 * System
 */
struct VDS_system *VDS_system_create(SDL_Renderer *ptr_renderer);
void VDS_system_destroy(struct VDS_system *ptr_sys);
int VDS_system_insert_layer(struct VDS_system *ptr_sys,
			    struct VDS_layer *ptr_layer);
struct VDS_layer *VDS_system_find_layer(struct VDS_system *ptr_sys,
					int layer_id);
bool VDS_system_is_dirty(const struct VDS_system *ptr_sys);
int VDS_system_render(struct VDS_system *ptr_sys);
int VDS_system_render_range(struct VDS_system *ptr_sys, int min_layer_id,
			    int max_layer_id);

/* ------------------------------------------------------------------------
 * Layer
 */
struct VDS_layer *VDS_layer_create(int layer_id);
void VDS_layer_destroy(struct VDS_layer *ptr_layer);
void VDS_layer_remove(struct VDS_layer *ptr_layer);
int VDS_layer_add_batch(struct VDS_layer *ptr_layer,
			struct VDS_shape_batch *ptr_batch);
int VDS_layer_insert_batch_after(struct VDS_layer *ptr_layer,
				 struct VDS_shape_batch *ptr_pos,
				 struct VDS_shape_batch *ptr_batch);
struct VDS_shape_batch *VDS_layer_find_batch(struct VDS_layer *ptr_layer,
					     int batch_id);
void VDS_layer_clear(struct VDS_layer *ptr_layer);
void VDS_layer_set_visible(struct VDS_layer *ptr_layer, bool visible);

/* ------------------------------------------------------------------------
 * Batch
 */
struct VDS_shape_batch *VDS_batch_create(int batch_id, int initial_verts);
void VDS_batch_destroy(struct VDS_shape_batch *ptr_batch);
void VDS_batch_remove(struct VDS_shape_batch *ptr_batch);
void VDS_batch_clear(struct VDS_shape_batch *ptr_batch);
void VDS_batch_set_texture(struct VDS_shape_batch *ptr_batch,
			   SDL_Texture *ptr_texture);
void VDS_batch_set_visible(struct VDS_shape_batch *ptr_batch, bool visible);

/* ------------------------------------------------------------------------
 * Filled shapes
 */
int VDS_draw_triangle(struct VDS_shape_batch *ptr_batch, SDL_FPoint p0,
		      SDL_FPoint p1, SDL_FPoint p2, SDL_FColor color);
int VDS_draw_rect_filled(struct VDS_shape_batch *ptr_batch, SDL_FRect rect,
			 SDL_FColor color);
int VDS_draw_rect_textured(struct VDS_shape_batch *ptr_batch, SDL_FRect rect,
			   SDL_FRect uv, SDL_FColor color);
int VDS_draw_round_rect_filled(struct VDS_shape_batch *ptr_batch,
			       SDL_FRect rect, float radius, SDL_FColor color);
int VDS_draw_polygon_filled(struct VDS_shape_batch *ptr_batch,
			    const SDL_FPoint *ptr_points, int count,
			    SDL_FColor color);
int VDS_draw_circle_filled(struct VDS_shape_batch *ptr_batch,
			   SDL_FPoint center, float radius, SDL_FColor color);
int VDS_draw_ellipse_filled(struct VDS_shape_batch *ptr_batch,
			    SDL_FPoint center, float rx, float ry,
			    SDL_FColor color);
int VDS_draw_sector_filled(struct VDS_shape_batch *ptr_batch,
			   SDL_FPoint center, float radius, float start_angle,
			   float end_angle, SDL_FColor color);
int VDS_draw_teardrop(struct VDS_shape_batch *ptr_batch, SDL_FPoint start,
		      float start_radius, SDL_FPoint end, float end_radius,
		      SDL_FColor color);

/* ------------------------------------------------------------------------
 * Strokes
 */
int VDS_draw_rect_outline(struct VDS_shape_batch *ptr_batch, SDL_FRect rect,
			  float thickness, SDL_FColor color);
int VDS_draw_round_rect_outline(struct VDS_shape_batch *ptr_batch,
				SDL_FRect rect, float radius, float thickness,
				SDL_FColor color);
int VDS_draw_circle_outline(struct VDS_shape_batch *ptr_batch,
			    SDL_FPoint center, float radius, float thickness,
			    SDL_FColor color);
int VDS_draw_ellipse_outline(struct VDS_shape_batch *ptr_batch,
			     SDL_FPoint center, float rx, float ry,
			     float thickness, SDL_FColor color);
int VDS_draw_line(struct VDS_shape_batch *ptr_batch, SDL_FPoint p0,
		  SDL_FPoint p1, float thickness, enum VDS_cap cap,
		  SDL_FColor color);
int VDS_draw_polyline(struct VDS_shape_batch *ptr_batch,
		      const SDL_FPoint *ptr_points, int count, float thickness,
		      enum VDS_cap cap, SDL_FColor color);
int VDS_draw_bezier(struct VDS_shape_batch *ptr_batch, SDL_FPoint p0,
		    SDL_FPoint p1, SDL_FPoint p2, float thickness,
		    enum VDS_cap cap, SDL_FColor color);
int VDS_draw_spline(struct VDS_shape_batch *ptr_batch,
		    const SDL_FPoint *ptr_points, float thickness,
		    enum VDS_cap cap, SDL_FColor color);
int VDS_draw_arc(struct VDS_shape_batch *ptr_batch, SDL_FPoint center,
		 float radius, float start_angle, float end_angle,
		 float thickness, enum VDS_cap cap, SDL_FColor color);

/* ------------------------------------------------------------------------
 * Geometry helpers
 */

/* Linear interpolation from a to b, t is element of [0, 1] */
static inline float VDS_lerp(float t, float a, float b)
{
	return t * (b - a) + a;
}

/* Mirror one coordinate component at mirror */
static inline float VDS_mirror(float value, float mirror)
{
	return 2.0f * mirror - value;
}

/* Point on the line from b towards a, at the distance offset from b */
static inline SDL_FPoint VDS_line_offset_point(SDL_FPoint a, SDL_FPoint b,
					       float offset)
{
	float dx = a.x - b.x;
	float dy = a.y - b.y;
	float len = SDL_sqrtf(dx * dx + dy * dy);
	SDL_FPoint p = b;

	if (len > 0.0f) {
		p.x += dx * (offset / len);
		p.y += dy * (offset / len);
	}
	return p;
}

/* True if p lies inside or on the circle */
static inline bool VDS_point_in_circle(SDL_FPoint p, SDL_FPoint center,
				       float radius)
{
	float dx = p.x - center.x;
	float dy = p.y - center.y;

	return dx * dx + dy * dy <= radius * radius;
}

#endif /* VERTEXDRAW_HEADER_GUARD */
