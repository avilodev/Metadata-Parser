#include "parsers/exif.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    T_BYTE      = 1,
    T_ASCII     = 2,
    T_SHORT     = 3,
    T_LONG      = 4,
    T_RATIONAL  = 5,
    T_SBYTE     = 6,
    T_UNDEFINED = 7,
    T_SSHORT    = 8,
    T_SLONG     = 9,
    T_SRATIONAL = 10,
};

static const int k_type_size[] = { 0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8, 4, 8 };

typedef enum { IFD_IMAGE, IFD_EXIF, IFD_GPS, IFD_INTEROP } IfdKind;

typedef struct GpsAcc {
    bool  has_lat, has_lon, has_alt;
    double lat, lon, alt;
    char  latref, lonref;
    int   altref;
} GpsAcc;

typedef struct Ctx {
    const uint8_t *base;
    size_t         len;
    bool           le;
    MetadataList  *out;
    int            ifd_depth;
} Ctx;

typedef struct TagName {
    uint16_t    tag;
    const char *name;
} TagName;

/* ---------- Tag name tables ---------- */

static const TagName TAGS_IMAGE[] = {
    {0x0100,"ImageWidth"},{0x0101,"ImageHeight"},{0x0102,"BitsPerSample"},
    {0x0103,"Compression"},{0x0106,"PhotometricInterpretation"},
    {0x010E,"ImageDescription"},{0x010F,"Make"},{0x0110,"Model"},
    {0x0111,"StripOffsets"},{0x0112,"Orientation"},
    {0x0115,"SamplesPerPixel"},{0x0116,"RowsPerStrip"},{0x0117,"StripByteCounts"},
    {0x011A,"XResolution"},{0x011B,"YResolution"},{0x011C,"PlanarConfiguration"},
    {0x0128,"ResolutionUnit"},{0x012D,"TransferFunction"},
    {0x0131,"Software"},{0x0132,"DateTime"},{0x013B,"Artist"},
    {0x013E,"WhitePoint"},{0x013F,"PrimaryChromaticities"},
    {0x0201,"JPEGInterchangeFormat"},{0x0202,"JPEGInterchangeFormatLength"},
    {0x0211,"YCbCrCoefficients"},{0x0213,"YCbCrPositioning"},
    {0x0214,"ReferenceBlackWhite"},{0x8298,"Copyright"},
    {0x8769,"ExifIFDPointer"},{0x8825,"GPSIFDPointer"},
    {0, NULL},
};

static const TagName TAGS_EXIF[] = {
    {0x829A,"ExposureTime"},{0x829D,"FNumber"},{0x8822,"ExposureProgram"},
    {0x8824,"SpectralSensitivity"},{0x8827,"ISOSpeedRatings"},{0x8828,"OECF"},
    {0x8830,"SensitivityType"},{0x8832,"RecommendedExposureIndex"},
    {0x9000,"ExifVersion"},{0x9003,"DateTimeOriginal"},{0x9004,"DateTimeDigitized"},
    {0x9010,"OffsetTime"},{0x9011,"OffsetTimeOriginal"},{0x9012,"OffsetTimeDigitized"},
    {0x9101,"ComponentsConfiguration"},{0x9102,"CompressedBitsPerPixel"},
    {0x9201,"ShutterSpeedValue"},{0x9202,"ApertureValue"},{0x9203,"BrightnessValue"},
    {0x9204,"ExposureBiasValue"},{0x9205,"MaxApertureValue"},{0x9206,"SubjectDistance"},
    {0x9207,"MeteringMode"},{0x9208,"LightSource"},{0x9209,"Flash"},
    {0x920A,"FocalLength"},{0x9214,"SubjectArea"},{0x927C,"MakerNote"},
    {0x9286,"UserComment"},{0x9290,"SubSecTime"},{0x9291,"SubSecTimeOriginal"},
    {0x9292,"SubSecTimeDigitized"},
    {0xA000,"FlashpixVersion"},{0xA001,"ColorSpace"},{0xA002,"PixelXDimension"},
    {0xA003,"PixelYDimension"},{0xA004,"RelatedSoundFile"},{0xA005,"InteropIFDPointer"},
    {0xA20E,"FocalPlaneXResolution"},{0xA20F,"FocalPlaneYResolution"},
    {0xA210,"FocalPlaneResolutionUnit"},{0xA214,"SubjectLocation"},
    {0xA215,"ExposureIndex"},{0xA217,"SensingMethod"},
    {0xA300,"FileSource"},{0xA301,"SceneType"},{0xA302,"CFAPattern"},
    {0xA401,"CustomRendered"},{0xA402,"ExposureMode"},{0xA403,"WhiteBalance"},
    {0xA404,"DigitalZoomRatio"},{0xA405,"FocalLengthIn35mmFilm"},
    {0xA406,"SceneCaptureType"},{0xA407,"GainControl"},{0xA408,"Contrast"},
    {0xA409,"Saturation"},{0xA40A,"Sharpness"},{0xA40B,"DeviceSettingDescription"},
    {0xA40C,"SubjectDistanceRange"},{0xA420,"ImageUniqueID"},
    {0xA430,"CameraOwnerName"},{0xA431,"BodySerialNumber"},
    {0xA432,"LensSpecification"},{0xA433,"LensMake"},{0xA434,"LensModel"},
    {0xA435,"LensSerialNumber"},
    {0, NULL},
};

static const TagName TAGS_GPS[] = {
    {0x0000,"GPSVersionID"},{0x0001,"GPSLatitudeRef"},{0x0002,"GPSLatitude"},
    {0x0003,"GPSLongitudeRef"},{0x0004,"GPSLongitude"},
    {0x0005,"GPSAltitudeRef"},{0x0006,"GPSAltitude"},
    {0x0007,"GPSTimeStamp"},{0x0008,"GPSSatellites"},{0x0009,"GPSStatus"},
    {0x000A,"GPSMeasureMode"},{0x000B,"GPSDOP"},
    {0x000C,"GPSSpeedRef"},{0x000D,"GPSSpeed"},
    {0x000E,"GPSTrackRef"},{0x000F,"GPSTrack"},
    {0x0010,"GPSImgDirectionRef"},{0x0011,"GPSImgDirection"},
    {0x0012,"GPSMapDatum"},{0x0013,"GPSDestLatitudeRef"},{0x0014,"GPSDestLatitude"},
    {0x0015,"GPSDestLongitudeRef"},{0x0016,"GPSDestLongitude"},
    {0x0017,"GPSDestBearingRef"},{0x0018,"GPSDestBearing"},
    {0x0019,"GPSDestDistanceRef"},{0x001A,"GPSDestDistance"},
    {0x001B,"GPSProcessingMethod"},{0x001C,"GPSAreaInformation"},
    {0x001D,"GPSDateStamp"},{0x001E,"GPSDifferential"},{0x001F,"GPSHPositioningError"},
    {0, NULL},
};

static const TagName TAGS_INTEROP[] = {
    {0x0001,"InteroperabilityIndex"},{0x0002,"InteroperabilityVersion"},
    {0x1000,"RelatedImageFileFormat"},{0x1001,"RelatedImageWidth"},
    {0x1002,"RelatedImageHeight"},
    {0, NULL},
};

static const TagName *table_for(IfdKind k) {
    switch (k) {
        case IFD_EXIF:    return TAGS_EXIF;
        case IFD_GPS:     return TAGS_GPS;
        case IFD_INTEROP: return TAGS_INTEROP;
        case IFD_IMAGE:
        default:          return TAGS_IMAGE;
    }
}

static const char *prefix_for(IfdKind k) {
    switch (k) {
        case IFD_EXIF:    return "Exif";
        case IFD_GPS:     return "GPS";
        case IFD_INTEROP: return "Interop";
        case IFD_IMAGE:
        default:          return "TIFF";
    }
}

static const char *lookup_tag_name(const TagName *t, uint16_t tag) {
    for (; t->name; t++) if (t->tag == tag) return t->name;
    return NULL;
}

/* ---------- Byte-order readers ---------- */

static uint16_t rd16(const Ctx *c, const uint8_t *p) {
    return c->le ? (uint16_t)(p[0] | ((uint16_t)p[1] << 8))
                 : (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
static uint32_t rd32(const Ctx *c, const uint8_t *p) {
    if (c->le) {
        return  (uint32_t)p[0]
             | ((uint32_t)p[1] << 8)
             | ((uint32_t)p[2] << 16)
             | ((uint32_t)p[3] << 24);
    }
    return ((uint32_t)p[0] << 24)
         | ((uint32_t)p[1] << 16)
         | ((uint32_t)p[2] << 8)
         |  (uint32_t)p[3];
}
static int32_t  rdi32(const Ctx *c, const uint8_t *p) { return (int32_t)rd32(c, p); }
static int16_t  rdi16(const Ctx *c, const uint8_t *p) { return (int16_t)rd16(c, p); }

static uint32_t read_any_int(const Ctx *c, uint16_t type, const uint8_t *p) {
    switch (type) {
        case T_BYTE: case T_UNDEFINED: return p[0];
        case T_SBYTE:                  return (uint32_t)(int8_t)p[0];
        case T_SHORT:                  return rd16(c, p);
        case T_SSHORT:                 return (uint32_t)rdi16(c, p);
        case T_LONG:  case T_SLONG:    return rd32(c, p);
    }
    return 0;
}

/* ---------- Enum stringifiers ---------- */

static const char *enum_orientation(uint32_t v) {
    static const char *t[] = {
        "unknown", "Horizontal (normal)", "Mirror horizontal", "Rotate 180",
        "Mirror vertical", "Mirror horizontal + rotate 270 CW",
        "Rotate 90 CW", "Mirror horizontal + rotate 90 CW", "Rotate 270 CW"
    };
    return v <= 8 ? t[v] : "unknown";
}
static const char *enum_resolution_unit(uint32_t v) {
    return v == 1 ? "none" : v == 2 ? "inches" : v == 3 ? "centimeters" : "unknown";
}
static const char *enum_exposure_program(uint32_t v) {
    static const char *t[] = {
        "Not defined", "Manual", "Program AE", "Aperture priority",
        "Shutter priority", "Creative (slow speed)", "Action (high speed)",
        "Portrait", "Landscape"
    };
    return v <= 8 ? t[v] : "unknown";
}
static const char *enum_metering(uint32_t v) {
    switch (v) {
        case 0: return "Unknown"; case 1: return "Average";
        case 2: return "Center-weighted average"; case 3: return "Spot";
        case 4: return "Multi-spot"; case 5: return "Pattern";
        case 6: return "Partial"; case 255: return "Other";
    }
    return "reserved";
}
static const char *enum_light_source(uint32_t v) {
    switch (v) {
        case 0: return "Unknown"; case 1: return "Daylight";
        case 2: return "Fluorescent"; case 3: return "Tungsten";
        case 4: return "Flash"; case 9: return "Fine weather";
        case 10: return "Cloudy"; case 11: return "Shade";
        case 12: return "Daylight fluorescent"; case 13: return "Day-white fluorescent";
        case 14: return "Cool-white fluorescent"; case 15: return "White fluorescent";
        case 17: return "Standard A"; case 18: return "Standard B"; case 19: return "Standard C";
        case 20: return "D55"; case 21: return "D65"; case 22: return "D75";
        case 23: return "D50"; case 24: return "ISO studio tungsten"; case 255: return "Other";
    }
    return "unknown";
}
static const char *enum_color_space(uint32_t v) {
    return v == 1 ? "sRGB" : v == 2 ? "Adobe RGB" : v == 0xFFFF ? "Uncalibrated" : "unknown";
}
static const char *enum_exposure_mode(uint32_t v) {
    return v == 0 ? "Auto" : v == 1 ? "Manual" : v == 2 ? "Auto bracket" : "unknown";
}
static const char *enum_white_balance(uint32_t v) {
    return v == 0 ? "Auto" : v == 1 ? "Manual" : "unknown";
}
static const char *enum_scene_capture(uint32_t v) {
    static const char *t[] = { "Standard", "Landscape", "Portrait", "Night scene" };
    return v < 4 ? t[v] : "unknown";
}
static const char *enum_gain_control(uint32_t v) {
    static const char *t[] = {
        "None", "Low gain up", "High gain up", "Low gain down", "High gain down"
    };
    return v < 5 ? t[v] : "unknown";
}
static const char *enum_contrast_like(uint32_t v) {
    return v == 0 ? "Normal" : v == 1 ? "Low/Soft" : v == 2 ? "High/Hard" : "unknown";
}
static const char *enum_subject_distance_range(uint32_t v) {
    return v == 0 ? "Unknown" : v == 1 ? "Macro"
         : v == 2 ? "Close view" : v == 3 ? "Distant view" : "unknown";
}
static const char *enum_sensing_method(uint32_t v) {
    static const char *t[] = {
        "", "Not defined", "One-chip color area", "Two-chip color area",
        "Three-chip color area", "Color sequential area", "",
        "Trilinear", "Color sequential linear"
    };
    return v <= 8 && t[v][0] ? t[v] : "unknown";
}
static const char *enum_custom_rendered(uint32_t v) {
    return v == 0 ? "Normal" : v == 1 ? "Custom" : "unknown";
}
static const char *enum_gps_alt_ref(uint32_t v) {
    return v == 0 ? "Above sea level" : v == 1 ? "Below sea level" : "unknown";
}

static void fmt_flash(uint32_t v, char *buf, size_t n) {
    const char *fired = (v & 0x01) ? "fired" : "did not fire";
    const char *mode;
    switch ((v >> 3) & 0x3) {
        case 0:  mode = "unknown mode";     break;
        case 1:  mode = "compulsory";       break;
        case 2:  mode = "compulsory off";   break;
        case 3:
        default: mode = "auto";             break;
    }
    const char *redeye = (v & 0x40) ? ", red-eye reduction" : "";
    snprintf(buf, n, "0x%02x (%s, %s%s)", v, fired, mode, redeye);
}

/* ---------- Value access ---------- */

static const uint8_t *value_ptr(const Ctx *c, uint16_t type, uint32_t count,
                                uint32_t val_off, const uint8_t *slot) {
    if (type < 1 || type > 12) return NULL;
    int ts = k_type_size[type];
    if (ts == 0) return NULL;
    uint64_t total = (uint64_t)ts * count;
    if (total <= 4) return slot;
    if (val_off > c->len) return NULL;
    if (total > c->len - val_off) return NULL;
    return c->base + val_off;
}

static double rat_u(const Ctx *c, const uint8_t *p) {
    uint32_t n = rd32(c, p), d = rd32(c, p + 4);
    return d == 0 ? 0.0 : (double)n / (double)d;
}
static double rat_s(const Ctx *c, const uint8_t *p) {
    int32_t  n = rdi32(c, p);
    uint32_t d = rd32(c, p + 4);
    return d == 0 ? 0.0 : (double)n / (double)d;
}

/* ---------- Generic fallback formatters ---------- */

static void format_num_list(const Ctx *c, uint16_t type,
                            const uint8_t *vp, uint32_t cnt,
                            char *out, size_t n) {
    int ts = k_type_size[type];
    if (ts <= 0) { snprintf(out, n, "(type %u)", type); return; }

    size_t pos = 0;
    uint32_t limit = cnt > 8 ? 8 : cnt;
    for (uint32_t i = 0; i < limit && pos + 20 < n; i++) {
        int w = 0;
        const uint8_t *p = vp + (size_t)i * ts;
        switch (type) {
            case T_BYTE:
            case T_UNDEFINED: w = snprintf(out+pos, n-pos, "%s%u", i?", ":"", p[0]); break;
            case T_SBYTE:     w = snprintf(out+pos, n-pos, "%s%d", i?", ":"", (int8_t)p[0]); break;
            case T_SHORT:     w = snprintf(out+pos, n-pos, "%s%u", i?", ":"", rd16(c, p)); break;
            case T_SSHORT:    w = snprintf(out+pos, n-pos, "%s%d", i?", ":"", rdi16(c, p)); break;
            case T_LONG:      w = snprintf(out+pos, n-pos, "%s%u", i?", ":"", rd32(c, p)); break;
            case T_SLONG:     w = snprintf(out+pos, n-pos, "%s%d", i?", ":"", rdi32(c, p)); break;
        }
        if (w > 0) pos += (size_t)w;
    }
    if (cnt > 8) snprintf(out+pos, n-pos, " ...(%u total)", cnt);
}

static void format_rat_list(const Ctx *c, bool is_signed,
                            const uint8_t *vp, uint32_t cnt,
                            char *out, size_t n) {
    size_t pos = 0;
    uint32_t limit = cnt > 4 ? 4 : cnt;
    for (uint32_t i = 0; i < limit && pos + 32 < n; i++) {
        const uint8_t *p = vp + (size_t)i * 8;
        double v = is_signed ? rat_s(c, p) : rat_u(c, p);
        int w = snprintf(out+pos, n-pos, "%s%g", i ? ", " : "", v);
        if (w > 0) pos += (size_t)w;
    }
    if (cnt > 4) snprintf(out+pos, n-pos, " ...(%u total)", cnt);
}

static void format_ascii(const uint8_t *vp, uint32_t cnt,
                         char *out, size_t n) {
    size_t slen = cnt;
    while (slen > 0 && (vp[slen-1] == 0 || vp[slen-1] == ' ')) slen--;
    size_t copy = slen >= n ? n - 1 : slen;
    memcpy(out, vp, copy);
    out[copy] = 0;
}

/* ---------- Per-tag dispatch ---------- */

static bool special_exif(Ctx *c, uint16_t tag, uint16_t type, uint32_t cnt,
                         const uint8_t *vp, char *key) {
    char v[256];
    switch (tag) {
        case 0x829A: /* ExposureTime */
            if (type == T_RATIONAL && cnt >= 1) {
                uint32_t n = rd32(c, vp), d = rd32(c, vp + 4);
                if (d == 0) snprintf(v, sizeof(v), "n/a");
                else if (n < d && n != 0)
                    snprintf(v, sizeof(v), "1/%g sec", (double)d / n);
                else
                    snprintf(v, sizeof(v), "%.3g sec", (double)n / d);
                metadata_add(c->out, key, v);
                return true;
            } break;
        case 0x829D: /* FNumber */
            if (type == T_RATIONAL && cnt >= 1) {
                snprintf(v, sizeof(v), "f/%.1f", rat_u(c, vp));
                metadata_add(c->out, key, v);
                return true;
            } break;
        case 0x920A: /* FocalLength */
            if (type == T_RATIONAL && cnt >= 1) {
                snprintf(v, sizeof(v), "%.1f mm", rat_u(c, vp));
                metadata_add(c->out, key, v);
                return true;
            } break;
        case 0xA405: /* FocalLengthIn35mmFilm */
            if (cnt >= 1) {
                snprintf(v, sizeof(v), "%u mm", read_any_int(c, type, vp));
                metadata_add(c->out, key, v);
                return true;
            } break;
        case 0x9204: /* ExposureBiasValue */
            if (type == T_SRATIONAL && cnt >= 1) {
                double b = rat_s(c, vp);
                snprintf(v, sizeof(v), "%+.2f EV", b);
                metadata_add(c->out, key, v);
                return true;
            } break;
        case 0x9202: /* ApertureValue (APEX) -> f-number */
            if (type == T_RATIONAL && cnt >= 1) {
                double apex = rat_u(c, vp);
                double fn = 1.0;
                for (double i = 0; i < apex / 2.0; i += 0.001) fn *= 1.001;
                /* TODO: compute pow(sqrt(2), apex) via libm once -lm is added */
                snprintf(v, sizeof(v), "%.2f (APEX, f/%.1f est.)", apex, fn);
                metadata_add(c->out, key, v);
                return true;
            } break;
        case 0x9207: metadata_add(c->out, key, enum_metering          (read_any_int(c,type,vp))); return true;
        case 0x9208: metadata_add(c->out, key, enum_light_source      (read_any_int(c,type,vp))); return true;
        case 0x9209: fmt_flash(read_any_int(c,type,vp), v, sizeof(v)); metadata_add(c->out, key, v); return true;
        case 0x8822: metadata_add(c->out, key, enum_exposure_program  (read_any_int(c,type,vp))); return true;
        case 0xA001: metadata_add(c->out, key, enum_color_space       (read_any_int(c,type,vp))); return true;
        case 0xA402: metadata_add(c->out, key, enum_exposure_mode     (read_any_int(c,type,vp))); return true;
        case 0xA403: metadata_add(c->out, key, enum_white_balance     (read_any_int(c,type,vp))); return true;
        case 0xA406: metadata_add(c->out, key, enum_scene_capture     (read_any_int(c,type,vp))); return true;
        case 0xA407: metadata_add(c->out, key, enum_gain_control      (read_any_int(c,type,vp))); return true;
        case 0xA408:
        case 0xA409:
        case 0xA40A: metadata_add(c->out, key, enum_contrast_like     (read_any_int(c,type,vp))); return true;
        case 0xA40C: metadata_add(c->out, key, enum_subject_distance_range(read_any_int(c,type,vp))); return true;
        case 0xA217: metadata_add(c->out, key, enum_sensing_method    (read_any_int(c,type,vp))); return true;
        case 0xA401: metadata_add(c->out, key, enum_custom_rendered   (read_any_int(c,type,vp))); return true;

        case 0x9000: /* ExifVersion */
        case 0xA000: /* FlashpixVersion */
            if (cnt == 4) {
                metadata_addf(c->out, key, "%c%c%c%c", vp[0], vp[1], vp[2], vp[3]);
                return true;
            } break;
        case 0x927C: /* MakerNote */
            metadata_addf(c->out, key, "present (%u bytes — vendor-specific, TODO)", cnt);
            return true;
        case 0x9286: { /* UserComment */
            if (cnt >= 8) {
                const char *text = (const char *)vp + 8;
                size_t tlen = cnt - 8;
                while (tlen > 0 && (text[tlen-1] == 0 || text[tlen-1] == ' ')) tlen--;
                if (tlen == 0) { metadata_add(c->out, key, "(empty)"); return true; }
                char *s = strndup(text, tlen);
                metadata_add(c->out, key, s ? s : "");
                free(s);
                return true;
            }
        } break;
    }
    return false;
}

static bool special_image(Ctx *c, uint16_t tag, uint16_t type, uint32_t cnt,
                          const uint8_t *vp, char *key) {
    (void)cnt;
    switch (tag) {
        case 0x0112: metadata_add(c->out, key, enum_orientation    (read_any_int(c,type,vp))); return true;
        case 0x0128: metadata_add(c->out, key, enum_resolution_unit(read_any_int(c,type,vp))); return true;
    }
    return false;
}

static bool special_gps(Ctx *c, uint16_t tag, uint16_t type, uint32_t cnt,
                        const uint8_t *vp, char *key, GpsAcc *g) {
    char v[128];
    switch (tag) {
        case 0x0001: /* LatitudeRef */
            if (type == T_ASCII && cnt >= 1) { g->latref = (char)vp[0];
                metadata_addf(c->out, key, "%c", (char)vp[0]); return true; }
            break;
        case 0x0003: /* LongitudeRef */
            if (type == T_ASCII && cnt >= 1) { g->lonref = (char)vp[0];
                metadata_addf(c->out, key, "%c", (char)vp[0]); return true; }
            break;
        case 0x0005: /* AltitudeRef */
            g->altref = (int)read_any_int(c, type, vp);
            metadata_add(c->out, key, enum_gps_alt_ref((uint32_t)g->altref));
            return true;
        case 0x0002: /* Latitude */
        case 0x0004: /* Longitude */
            if (type == T_RATIONAL && cnt == 3) {
                double d = rat_u(c, vp);
                double m = rat_u(c, vp + 8);
                double s = rat_u(c, vp + 16);
                double dec = d + m / 60.0 + s / 3600.0;
                if (tag == 0x0002) { g->lat = dec; g->has_lat = true; }
                else               { g->lon = dec; g->has_lon = true; }
                snprintf(v, sizeof(v), "%d°%d'%.2f\"", (int)d, (int)m, s);
                metadata_add(c->out, key, v);
                return true;
            } break;
        case 0x0006: /* Altitude */
            if (type == T_RATIONAL && cnt >= 1) {
                g->alt = rat_u(c, vp); g->has_alt = true;
                snprintf(v, sizeof(v), "%.2f m", g->alt);
                metadata_add(c->out, key, v);
                return true;
            } break;
        case 0x0007: /* TimeStamp */
            if (type == T_RATIONAL && cnt == 3) {
                double h = rat_u(c, vp);
                double m = rat_u(c, vp + 8);
                double s = rat_u(c, vp + 16);
                snprintf(v, sizeof(v), "%02d:%02d:%06.3f UTC", (int)h, (int)m, s);
                metadata_add(c->out, key, v);
                return true;
            } break;
    }
    return false;
}

/* ---------- IFD walker ---------- */

static int walk_ifd(Ctx *c, uint32_t ifd_off, IfdKind kind, GpsAcc *gps);

static void emit_generic(Ctx *c, const char *key, uint16_t type,
                         uint32_t cnt, const uint8_t *vp) {
    char v[512];
    switch (type) {
        case T_ASCII:
            format_ascii(vp, cnt, v, sizeof(v));
            metadata_add(c->out, key, v);
            break;
        case T_RATIONAL:
        case T_SRATIONAL:
            format_rat_list(c, type == T_SRATIONAL, vp, cnt, v, sizeof(v));
            metadata_add(c->out, key, v);
            break;
        case T_BYTE: case T_SBYTE: case T_UNDEFINED:
        case T_SHORT: case T_SSHORT: case T_LONG: case T_SLONG:
            format_num_list(c, type, vp, cnt, v, sizeof(v));
            metadata_add(c->out, key, v);
            break;
        default:
            metadata_addf(c->out, key, "(type=%u count=%u)", type, cnt);
            break;
    }
}

static int walk_ifd(Ctx *c, uint32_t ifd_off, IfdKind kind, GpsAcc *gps) {
    if (c->ifd_depth > 4) return -1;
    if (ifd_off < 8 || ifd_off + 2 > c->len) return -1;

    uint16_t count = rd16(c, c->base + ifd_off);
    uint32_t eoff  = ifd_off + 2;
    if ((uint64_t)eoff + (uint64_t)12 * count + 4 > c->len) return -1;

    c->ifd_depth++;
    const char *prefix = prefix_for(kind);
    const TagName *table = table_for(kind);

    for (uint16_t i = 0; i < count; i++) {
        const uint8_t *e = c->base + eoff + 12u * i;
        uint16_t tag   = rd16(c, e);
        uint16_t type  = rd16(c, e + 2);
        uint32_t cnt   = rd32(c, e + 4);
        uint32_t val32 = rd32(c, e + 8);

        /* Sub-IFD pointers: recurse, don't emit as data. */
        if (kind == IFD_IMAGE && tag == 0x8769) { walk_ifd(c, val32, IFD_EXIF, gps); continue; }
        if (kind == IFD_IMAGE && tag == 0x8825) { walk_ifd(c, val32, IFD_GPS,  gps); continue; }
        if (kind == IFD_EXIF  && tag == 0xA005) { walk_ifd(c, val32, IFD_INTEROP, gps); continue; }

        const uint8_t *vp = value_ptr(c, type, cnt, val32, e + 8);
        if (!vp) continue;

        const char *name = lookup_tag_name(table, tag);
        char key[96];
        if (name) snprintf(key, sizeof(key), "%s:%s", prefix, name);
        else      snprintf(key, sizeof(key), "%s:0x%04X", prefix, tag);

        bool handled = false;
        if      (kind == IFD_EXIF)  handled = special_exif (c, tag, type, cnt, vp, key);
        else if (kind == IFD_IMAGE) handled = special_image(c, tag, type, cnt, vp, key);
        else if (kind == IFD_GPS)   handled = special_gps  (c, tag, type, cnt, vp, key, gps);

        if (!handled) emit_generic(c, key, type, cnt, vp);
    }

    /* IFD0 may chain to IFD1 (thumbnail directory). */
    if (kind == IFD_IMAGE) {
        uint32_t next = rd32(c, c->base + eoff + 12u * count);
        if (next != 0 && next < c->len && c->ifd_depth <= 1) {
            walk_ifd(c, next, IFD_IMAGE, gps);
        }
    }

    c->ifd_depth--;
    return 0;
}

int exif_parse_tiff(const uint8_t *tiff, size_t len, MetadataList *out) {
    if (!tiff || len < 8) return -1;

    bool le;
    if (tiff[0] == 'I' && tiff[1] == 'I') le = true;
    else if (tiff[0] == 'M' && tiff[1] == 'M') le = false;
    else return -1;

    Ctx c = { .base = tiff, .len = len, .le = le, .out = out, .ifd_depth = 0 };

    uint16_t magic = rd16(&c, tiff + 2);
    if (magic != 0x002A) return -1;

    uint32_t ifd0_off = rd32(&c, tiff + 4);
    metadata_add(out, "Exif ByteOrder", le ? "little-endian (II)" : "big-endian (MM)");

    GpsAcc gps = {0};
    int rc = walk_ifd(&c, ifd0_off, IFD_IMAGE, &gps);

    /* Derived: combined decimal coordinate. */
    if (gps.has_lat && gps.has_lon) {
        double lat = (gps.latref == 'S' || gps.latref == 's') ? -gps.lat : gps.lat;
        double lon = (gps.lonref == 'W' || gps.lonref == 'w') ? -gps.lon : gps.lon;
        metadata_addf(out, "GPS:Coordinates", "%.6f, %.6f", lat, lon);
        if (gps.has_alt) {
            double alt = (gps.altref == 1) ? -gps.alt : gps.alt;
            metadata_addf(out, "GPS:AltitudeSigned", "%.2f m", alt);
        }
        metadata_addf(out, "GPS:GoogleMapsURL",
                      "https://maps.google.com/?q=%.6f,%.6f", lat, lon);
    }

    return rc;
}
