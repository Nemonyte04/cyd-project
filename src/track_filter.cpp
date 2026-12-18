#include "track_filter.h"
#include <string.h>
#include <strings.h>
bool hasMp3Extension(const char* name){
    uint8_t length = strlen(name);
    char str[] = ".mp3";
    if (strcasecmp(name + (length -4), str ) == 0){
        return true;
    }
    else {
        return false;
    }
    return false;
}