/* Valori letti da FFmpeg e da Kodi mentre lavorano; li cambia Tweaks.cpp. */
int vita_max_pixels = 854 * 480;
int vita_max_bandwidth = 2500000;
int vita_skip_loop_filter = 8; /* AVDISCARD_NONREF */
int vita_image_side = 1024;
int vita_video_output = 0; /* 0 automatico, 1 GPU, 2 Compatible */
int vita_hw_video = 1; /* H.264 on the video chip */
int vita_hw_state = 0; /* 0 not used yet, 1 in use, 2 not possible for the last video */
