#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
struct SDL_Window;
union SDL_Event;
#include "display_layout.h"
#include "frame_views.h"
#include "desktop/hires_present.h"
void SmwFeaturesInit(void);
bool SmwSidebarEnabled(void);
void SmwPrepareFrame(int drawable_w,int drawable_h,int *frame_w,int *frame_h);
int SmwDrawFrame(uint8_t *dst,size_t pitch,const uint8_t *field,int frame_w,int frame_h,double alpha);
int SmwDrawHiresFrame(uint8_t *dst,size_t pitch,const SnesHiresField *field,int frame_w,int frame_h,double alpha);
int SmwPresentFrame(const uint8_t *field,int field_w,int field_h,int drawable_w,int drawable_h,SnesDesktopPresentSurface *out_surface);
void SmwComputeViewport(int frame_w,int frame_h,int drawable_w,int drawable_h,SnesDisplayViewport *viewport);
void SmwAttachWindow(struct SDL_Window *window);
int SmwWindowBaseWidth(int frame_w);
int SmwWindowBaseHeight(void);
int SmwHandleEvent(const union SDL_Event *event);
bool SmwFrameBegin(uint32_t *inputs);
void SmwFrameEnd(void);
void SmwHaptic(int strength); /* 1 button, 2 hit; iOS bridge / no-op elsewhere */
