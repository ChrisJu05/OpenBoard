// Window module Code file
/*
Created by Christopher Jung 04.04.2026
(OpenBoard version, see window.hpp for the changes)

This File Contains the Definitions for the window expansion module.
It is intended to make the Creation, managment, and updating of appliction
window easyer and more compact in code.
*/

// Primarry Header File
#include "window.hpp"


// Function that renders the source texture on to the Destination texture in Anti Aliasing manner without affecting annything else.
// Note That only Even downscaling factors make sense.
// (does not clear ptr_src_texture befor rendering)
bool AliasingRender(SDL_Renderer* ptr_renderer, SDL_Texture* ptr_src_texture, SDL_Texture* ptr_dst_texture){

  // Validat the input
  if(!ptr_renderer || !ptr_src_texture || !ptr_dst_texture) return false;

  // Get the destination Texture from the renderer (so it can be reset after function completes)
  SDL_Texture* ptr_render_targed = SDL_GetRenderTarget(ptr_renderer);

  // Record Texture Propertys (so they can be reset after)
  SDL_ScaleMode src_ScaleMode;
  SDL_ScaleMode dst_ScaleMode;

  SDL_BlendMode scr_BlendMode;
  SDL_BlendMode dst_BlendMode;

  SDL_GetTextureScaleMode(ptr_src_texture, &src_ScaleMode);
  SDL_GetTextureScaleMode(ptr_dst_texture, &dst_ScaleMode);

  SDL_GetTextureBlendMode(ptr_src_texture, &scr_BlendMode);
  SDL_GetTextureBlendMode(ptr_dst_texture, &dst_BlendMode);

  // Set Scale nad Blend Mode Properys to Linear and Blend
  SDL_SetTextureScaleMode(ptr_src_texture, SDL_SCALEMODE_LINEAR);
  SDL_SetTextureScaleMode(ptr_dst_texture, SDL_SCALEMODE_LINEAR);

  SDL_SetTextureBlendMode(ptr_src_texture, SDL_BLENDMODE_BLEND);
  SDL_SetTextureBlendMode(ptr_dst_texture, SDL_BLENDMODE_BLEND);

  // Render Source on to destination
  if(!SDL_SetRenderTarget(ptr_renderer, ptr_dst_texture)) return false;
  if(!SDL_RenderTexture(ptr_renderer, ptr_src_texture, NULL, NULL)) return false;

  // Reset Texture Propertys
  SDL_SetTextureScaleMode(ptr_src_texture, src_ScaleMode);
  SDL_SetTextureScaleMode(ptr_dst_texture, dst_ScaleMode);

  SDL_SetTextureBlendMode(ptr_src_texture, scr_BlendMode);
  SDL_SetTextureBlendMode(ptr_dst_texture, dst_BlendMode);

  // Reset Render Targed
  return SDL_SetRenderTarget(ptr_renderer, ptr_render_targed);
}



// Function for Initializing Window Struct
// sets all pointers to NULL and sets default values to acceptable start values
void InitWindowStruct(struct AplicationWindow *ptr_Window){

  // Validate Input
  if(!ptr_Window) return;

  // Null all pointers
  ptr_Window->ptr_window = NULL;
  ptr_Window->ptr_renderer = NULL;
  ptr_Window->ptr_window_texture = NULL;

  ptr_Window->upscaling_factor = 1;
  ptr_Window->window_pixel_size.x = 0;
  ptr_Window->window_pixel_size.y = 0;
  ptr_Window->window_pixel_size.w = 400;
  ptr_Window->window_pixel_size.h = 200;

  ptr_Window->window_logical_size.x = 0;
  ptr_Window->window_logical_size.y = 0;
  ptr_Window->window_logical_size.w = 400;
  ptr_Window->window_logical_size.h = 200;

  ptr_Window->use_pointsize = false;

  ptr_Window->display_content_scale = 1.0f;
  ptr_Window->usr_scale = 1.0f;
  ptr_Window->ui_scale = 1.0f;

  ptr_Window->last_resize_time = 0;

  ptr_Window->background_color.r = 0;
  ptr_Window->background_color.g = 0;
  ptr_Window->background_color.b = 0;
  ptr_Window->background_color.a = 0;

  ptr_Window->ImGUI_context = NULL;
  ptr_Window->ptr_vertex_system = NULL;

  return;
}



// Function for setting up window Texture
// return true on sucsess and false on fail
// Is called after the window and the renderer are created to set up the rest
// Note only Evven Values make sens for upscaling values
bool SetUpWindowTexture(struct AplicationWindow *ptr_Window, int upscaling_factor, float usr_scale, bool use_pointsize){

  // Validate Input
  if(!ptr_Window) return false;
  if(ptr_Window->ptr_window_texture) return false;

  // return value holder
  bool b_ret;

  // Fill in Window Parameters
  // Logical window size
  b_ret = SDL_GetWindowSize(ptr_Window->ptr_window, &(ptr_Window->window_logical_size.w), &(ptr_Window->window_logical_size.h));
  if(!b_ret) return false;

  // Pixel window size
  b_ret = SDL_GetWindowSizeInPixels(ptr_Window->ptr_window, &(ptr_Window->window_pixel_size.w), &(ptr_Window->window_pixel_size.h));
  if(!b_ret) return false;

  ptr_Window->display_content_scale = SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(ptr_Window->ptr_window));
  if(ptr_Window->display_content_scale == 0) ptr_Window->display_content_scale = 1.0f;

  ptr_Window->upscaling_factor = upscaling_factor;
  ptr_Window->usr_scale = usr_scale;
  ptr_Window->use_pointsize = use_pointsize;

  ptr_Window->ui_scale = ptr_Window->display_content_scale * ptr_Window->usr_scale;

  // make shore the cordinates are 0:
  ptr_Window->window_pixel_size.x = 0;
  ptr_Window->window_pixel_size.y = 0;
  ptr_Window->window_logical_size.x = 0;
  ptr_Window->window_logical_size.y = 0;

  // Create a Texture for the Window
  ptr_Window->ptr_window_texture = SDL_CreateTexture(ptr_Window->ptr_renderer, DEFAULT_PIXELFORMAT, SDL_TEXTUREACCESS_TARGET, ptr_Window->window_pixel_size.w * ptr_Window->upscaling_factor, ptr_Window->window_pixel_size.h * ptr_Window->upscaling_factor);
  if(!ptr_Window->ptr_window_texture) return false;

  // Set Texture scale Mode so that downsampling results in anti alisaing
  b_ret = SDL_SetTextureScaleMode(ptr_Window->ptr_window_texture, SDL_SCALEMODE_LINEAR);
  if(!b_ret) return false;

  // Set the Window Texture as the Renderer Targed
  b_ret = SDL_SetRenderTarget(ptr_Window->ptr_renderer, ptr_Window->ptr_window_texture);
  if(!b_ret) return false;

  return true;
}



// Renders SDL3 Contents to the window (call before UpdateWindow)
bool RenderWindow(struct AplicationWindow *ptr_Window){

        // Validate Input
        if(!ptr_Window) return false;

        // bool return value
        bool b_ret;

        // Clear the window
        b_ret = SDL_SetRenderTarget(ptr_Window->ptr_renderer, NULL);
        if(!b_ret) return false;

        b_ret = SDL_SetRenderDrawColor(ptr_Window->ptr_renderer, 0, 0, 0, 0);
        if(!b_ret) return false;

        // Render the window texture to the window
        b_ret = SDL_RenderTexture(ptr_Window->ptr_renderer, ptr_Window->ptr_window_texture, NULL, NULL);
        if(!b_ret) return false;

        return true;
}


// Function for Updating the window frame (typ. called after drawing is complete)
// Clears the window (but not the window texture) and renders the window texture to the screen (also resets the renderer draw collor to all 0)
bool UpdateWindow(struct AplicationWindow *ptr_Window){

  // Validate Input
  if(!ptr_Window) return false;

  // bool return value
  bool b_ret;
  /*
  // Clear the window
  b_ret = SDL_SetRenderTarget(ptr_Window->ptr_renderer, NULL);
  if(!b_ret) return false;

  b_ret = SDL_SetRenderDrawColor(ptr_Window->ptr_renderer, 0, 0, 0, 0);
  if(!b_ret) return false;

  // Render the window texture to the window
  b_ret = SDL_RenderTexture(ptr_Window->ptr_renderer, ptr_Window->ptr_window_texture, NULL, NULL);
  if(!b_ret) return false;
  */
  // Update the window
  b_ret = SDL_RenderPresent(ptr_Window->ptr_renderer);
  if(!b_ret) return false;

  b_ret = SDL_RenderClear(ptr_Window->ptr_renderer);
  if(!b_ret) return false;

  // Reset the render Targed
  b_ret = SDL_SetRenderTarget(ptr_Window->ptr_renderer, ptr_Window->ptr_window_texture);
  if(!b_ret) return false;

  return true;
}



// Function for Handeling window resizing
// Recreates the window texture if the window size changed. Cheap if nothing
// changed, so it can be called every frame (OpenBoard does that, because a
// debounce would miss the last resize event).
int HandlWindowResizing(struct AplicationWindow *ptr_Window){

  if(!ptr_Window || !ptr_Window->ptr_window) return 1;

  // bool return value
  bool b_ret;

  // Logical window size
  b_ret = SDL_GetWindowSize(ptr_Window->ptr_window, &(ptr_Window->window_logical_size.w), &(ptr_Window->window_logical_size.h));
  if(!b_ret) return 16;

  // Pixel window size
  b_ret = SDL_GetWindowSizeInPixels(ptr_Window->ptr_window, &(ptr_Window->window_pixel_size.w), &(ptr_Window->window_pixel_size.h));
  if(!b_ret) return 17;

  int want_w = ptr_Window->window_pixel_size.w * ptr_Window->upscaling_factor;
  int want_h = ptr_Window->window_pixel_size.h * ptr_Window->upscaling_factor;
  if(want_w < 1 || want_h < 1) return 0; // minimized

  // Resize Window Texture if window size has changed
  if(!ptr_Window->ptr_window_texture || want_w != ptr_Window->ptr_window_texture->w || want_h != ptr_Window->ptr_window_texture->h){

    // set renderer targed to Window so that ptr_Window->ptr_window_texture can be destroyed
    b_ret = SDL_SetRenderTarget(ptr_Window->ptr_renderer, NULL);
    if(!b_ret) return 10;

    // Destroy the window Texture (returns void)
    SDL_DestroyTexture(ptr_Window->ptr_window_texture);

    // Create a new window texture with the right size
    ptr_Window->ptr_window_texture = SDL_CreateTexture(ptr_Window->ptr_renderer, DEFAULT_PIXELFORMAT, SDL_TEXTUREACCESS_TARGET, want_w, want_h);
    if(!ptr_Window->ptr_window_texture) return 9;

    // Set the texture scaling mode to act anti alizing like
    b_ret = SDL_SetTextureScaleMode(ptr_Window->ptr_window_texture, SDL_SCALEMODE_LINEAR); // SDL_SCALEMODE_LINEAR
    if(!b_ret) return 10;

    // set the new texture as the Render Targed
    b_ret = SDL_SetRenderTarget(ptr_Window->ptr_renderer, ptr_Window->ptr_window_texture);
    if(!b_ret) return 10;

    // set time stamp
    ptr_Window->last_resize_time = SDL_GetTicks();
  }

  // Resizing Complet => Return sucssfull
  return 0;
}





// Function for updating the user scale
void UpdateWindowUserScale(struct AplicationWindow *ptr_Window, float new_scale){

  // Verify Input
  if(!ptr_Window || new_scale <= 0) return;

  // Update Scale values
  ptr_Window->usr_scale = new_scale;
  ptr_Window->ui_scale = ptr_Window->usr_scale * ptr_Window->display_content_scale;
}


// Function for safely Destroying a Application window (including its renderer)
// for a AplicationWindow struct allocated in heap memmory
void DestroyAplicationWindow_heap(struct AplicationWindow *ptr_Window){

        // Validate input
        if(!ptr_Window) return;

        // ImGui first (the renderer backend frees its textures through the renderer)
        if(ptr_Window->ImGUI_context){
                ImGui::SetCurrentContext(ptr_Window->ImGUI_context);
                ImGui_ImplSDLRenderer3_Shutdown();
                ImGui_ImplSDL3_Shutdown();
                ImGui::DestroyContext(ptr_Window->ImGUI_context);
        }

        if(ptr_Window->ptr_vertex_system)  VDS_system_destroy(ptr_Window->ptr_vertex_system);
        if(ptr_Window->ptr_window_texture) SDL_DestroyTexture(ptr_Window->ptr_window_texture);
        if(ptr_Window->ptr_renderer)       SDL_DestroyRenderer(ptr_Window->ptr_renderer);
        if(ptr_Window->ptr_window)         SDL_DestroyWindow(ptr_Window->ptr_window);

        // Reset all fields -> ptr_window == NULL marks the window as closed
        InitWindowStruct(ptr_Window);

        // free the AplicationWindow structure
        free(ptr_Window);

        return;
}


// Function for safely Destroying a Application window (including its renderer)
// for a AplicationWindow struct allocated in stack memmory or globaly defined
void DestroyAplicationWindow_stack(struct AplicationWindow *ptr_Window){

        // Validate input
        if(!ptr_Window) return;

        // ImGui first (the renderer backend frees its textures through the renderer)
        if(ptr_Window->ImGUI_context){
                ImGui::SetCurrentContext(ptr_Window->ImGUI_context);
                ImGui_ImplSDLRenderer3_Shutdown();
                ImGui_ImplSDL3_Shutdown();
                ImGui::DestroyContext(ptr_Window->ImGUI_context);
        }

        if(ptr_Window->ptr_vertex_system)  VDS_system_destroy(ptr_Window->ptr_vertex_system);
        if(ptr_Window->ptr_window_texture) SDL_DestroyTexture(ptr_Window->ptr_window_texture);
        if(ptr_Window->ptr_renderer)       SDL_DestroyRenderer(ptr_Window->ptr_renderer);
        if(ptr_Window->ptr_window)         SDL_DestroyWindow(ptr_Window->ptr_window);

        // Reset all fields -> ptr_window == NULL marks the window as closed
        InitWindowStruct(ptr_Window);

        return;
}


bool SetUpDefaultWidow(struct AplicationWindow* ptr_Window, const char* title,
                       int width, int height, bool gpu_renderer, int vsync) {

        // Validate input
        if(!ptr_Window) return false;

        // return holding variable
        bool b_ret = false;

        // Initialize window struct
        InitWindowStruct(ptr_Window);

        ptr_Window->ptr_window = SDL_CreateWindow(title, width, height,
                                        SDL_WINDOW_RESIZABLE |
                                        SDL_WINDOW_HIGH_PIXEL_DENSITY);
        if(!ptr_Window->ptr_window) {
                // Log Error and Exit.
                SDL_Log("ERROR: Failed Create Window: %s",
                SDL_GetError());
                return false;
        }

        /* Create a Renderer (2D Rendering context) for the Window
         * (ALTERNATIVELY a GPU Renderer can be created).
         * Note "Primary_Window_Renderer" is the nmae of the renderer
         * (can be null) is usefull to name if multiple renderers exist.
         */
        if(!gpu_renderer) {
                ptr_Window->ptr_renderer = SDL_CreateRenderer(ptr_Window->ptr_window, NULL);
        } else {
                // Device = NULL => Create GPU device
                ptr_Window->ptr_renderer = SDL_CreateGPURenderer(NULL, ptr_Window->ptr_window);
                // No suitable GPU: use whatever renderer SDL can offer
                if(!ptr_Window->ptr_renderer)
                        ptr_Window->ptr_renderer = SDL_CreateRenderer(ptr_Window->ptr_window, NULL);
        }

        if(!(ptr_Window->ptr_renderer)) {
                // Log Error and Exit.
                SDL_Log("ERROR: Failed Create Renderer: %s",
                        SDL_GetError());
                return false;
        }

        // Set default Blend Mode
        SDL_SetRenderDrawBlendMode(ptr_Window->ptr_renderer, SDL_BLENDMODE_BLEND);

        /* Set the renderer Vsync (Recomended 1)
         * Vsync is set to 1 => Update with every vertiacal refresh
         * The vsync parameter can be 1 to synchronize present with every
         * vertical refresh, 2 to synchronize present with every second vertical
         * refresh, etc.
         * Alternatively it can be set to SDL_RENDERER_VSYNC_ADAPTIVE for
         * adaptive Vsync; or SDL_RENDERER_VSYNC_DISABLED.
         * Note: Depending on the platform this setting may cause performance
         * prebblems
        */
        // Only ONE window should use vsync, otherwise each present waits for a
        // vblank and the frame rate is divided by the number of windows.
        b_ret = SDL_SetRenderVSync(ptr_Window->ptr_renderer, vsync);
        if(!b_ret) SDL_Log("ERROR: Failed Set Renderer VSync: %s",
                SDL_GetError());

        // start by setting up the Window Texture (struct AplicationWindow *ptr_Window, int upscaling_factor, float usr_scale, bool use_pointsize)
        b_ret = SetUpWindowTexture(ptr_Window, 2, 1.0f, true); // only even numbers make sens for upsacling values
        if(!b_ret) {
                SDL_Log("ERROR: Failed to set up window texture: %s", SDL_GetError());
                return false;
        }

        // set window Background Collor
        ptr_Window->background_color.r    = 30;
        ptr_Window->background_color.g    = 30;
        ptr_Window->background_color.b    = 30;
        ptr_Window->background_color.a    = 255;

        // Test if pointsize should be used (optional)
        if(ptr_Window->window_pixel_size.w == ptr_Window->window_logical_size.w
        && ptr_Window->window_pixel_size.h == ptr_Window->window_logical_size.h)
        ptr_Window->use_pointsize = false;

        // Setting up Vertex Draw system with one Layer
        ptr_Window->ptr_vertex_system = VDS_system_create(ptr_Window->ptr_renderer);
        if(!ptr_Window->ptr_vertex_system){
                SDL_Log("ERROR: Failed Create Vertex System: %s",
                        SDL_GetError());
                return false;
        }

        struct VDS_layer *ptr_layer = VDS_layer_create(1);
        if(!ptr_layer){
                SDL_Log("ERROR: Failed Create Vertex Layer: %s",
                        SDL_GetError());
                return false;
        }

        struct VDS_shape_batch* ptr_batch = VDS_batch_create(1, VDS_DEFAULT_VERTS);
        if(!ptr_batch){
                SDL_Log("ERROR: Failed Create Vertex Batch: %s",
                        SDL_GetError());
                return false;
        }

        VDS_layer_add_batch(ptr_layer, ptr_batch);
        VDS_system_insert_layer(ptr_Window->ptr_vertex_system, ptr_layer);

        // --- ImGui: one context per window ---------------------------------
        ImGuiContext* ctx = ImGui::CreateContext();
        if(!ctx) return false;
        // CreateContext() only makes itself current if no context exists yet,
        // so this is REQUIRED for the second window:
        ImGui::SetCurrentContext(ctx);

        // OpenBoard: the application adds its font (loaded from memory) itself,
        // and Dear ImGui must not write an imgui.ini file with stdio.
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = NULL;
        io.LogFilename = NULL;

        if(!ImGui_ImplSDL3_InitForSDLRenderer(ptr_Window->ptr_window, ptr_Window->ptr_renderer)) {
                ImGui::DestroyContext(ctx);
                return false;
        }
        if(!ImGui_ImplSDLRenderer3_Init(ptr_Window->ptr_renderer)) {
                ImGui_ImplSDL3_Shutdown();
                ImGui::DestroyContext(ctx);
                return false;
        }

        // Only store it once the backends are up, so Destroy knows it can shut them down
        ptr_Window->ImGUI_context = ctx;

        return true;
}




// Starts a frame for one window. Returns false if the window is closed.
bool BeginWindowFrame(struct AplicationWindow* ptr_Window){

        if(!ptr_Window || !ptr_Window->ptr_window) return false;

        ImGui::SetCurrentContext(ptr_Window->ImGUI_context);
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        SDL_SetRenderTarget(ptr_Window->ptr_renderer, ptr_Window->ptr_window_texture);
        SDL_SetRenderDrawColor(ptr_Window->ptr_renderer,
                ptr_Window->background_color.r, ptr_Window->background_color.g,
                ptr_Window->background_color.b, ptr_Window->background_color.a);
        SDL_RenderClear(ptr_Window->ptr_renderer);
        return true;
}

// Ends the frame: VDS -> window texture -> window, ImGui on top, present.
bool EndWindowFrame(struct AplicationWindow* ptr_Window){

        if(!ptr_Window || !ptr_Window->ptr_window) return false;

        ImGui::SetCurrentContext(ptr_Window->ImGUI_context);

        VDS_system_render(ptr_Window->ptr_vertex_system);

        if(!RenderWindow(ptr_Window)) return false;

        ImGui::Render();
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), ptr_Window->ptr_renderer);

        return UpdateWindow(ptr_Window);
}





// END
