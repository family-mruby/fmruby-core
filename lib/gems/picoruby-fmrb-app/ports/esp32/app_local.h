#pragma once

void mrb_fmrb_gfx_init(mrb_state *mrb);
void mrb_fmrb_gfx_final(mrb_state *mrb);
// The drawing origin of an FmrbGfx (gfx.c), for the pointer events app.c makes.
bool fmrb_gfx_origin_of(mrb_state *mrb, mrb_value gfx, int *ox, int *oy);
// The drawer number of an FmrbGfx (gfx.c); raises when it draws on nothing.
int32_t fmrb_gfx_mrb_drawer(mrb_state *mrb, mrb_value gfx);
// FmrbGfx::Mesh, FmrbGfx::Camera3D and FmrbGfx's 3D methods (gfx3d.c), set up
// when an app first names one of the classes (src/lazy_mrblib.c).
void fmrb_gfx3d_mrb_define(mrb_state *mrb);
void mrb_fmrb_gfx_block_init(mrb_state *mrb);
void mrb_fmrb_toml_init(mrb_state *mrb);

//void mrb_fmrb_audio_init(mrb_state *mrb);
//void mrb_fmrb_audio_final(mrb_state *mrb);

