// stb_image (public domain, github.com/nothings/stb): kann auch progressive
// JPEGs und PNGs, die der JPEG-Decoder im ROM nicht schafft. Speicher kommt per
// malloc, groessere Bloecke landen dadurch im PSRAM.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 4096
// Alles ins PSRAM: der interne RAM ist knapp
#include "esp_heap_caps.h"
#define STBI_MALLOC(sz)       heap_caps_malloc((sz), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define STBI_REALLOC(p, newsz) heap_caps_realloc((p), (newsz), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define STBI_FREE(p)          heap_caps_free(p)
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#include "stb_image.h"
