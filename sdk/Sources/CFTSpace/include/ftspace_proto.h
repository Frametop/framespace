/* The protocol between apps and framespace, the shared space's render server (DESIGN.md).
 *
 * An app connects a SOCK_SEQPACKET socket to the abstract address @framespace_app. One packet is
 * one message: an ft_head, then the struct its type names, nothing more. A mesh or a texture
 * comes with one file descriptor (SCM_RIGHTS), a memfd holding its data, sealed with at least
 * F_SEAL_SHRINK and F_SEAL_WRITE (the server refuses one that isn't). Numbers are the
 * machine's own (the server and its apps share a machine): little-endian on the Frame.
 *
 * The app names its scenes, entities, meshes, textures and materials with ids of its own,
 * 1 and up (0 means none). Changes wait until FT_COMMIT and are then applied together, so a
 * picture never shows half of an update. Closing the connection takes away everything the app
 * made. The server answers with the FT_EV_ messages; it closes the connection on a message it
 * can't take, after an FT_EV_ERROR saying why.
 *
 * Coordinates are metres, right-handed, +y up, -z away from the viewer. A scene's own space has
 * its origin at the middle of its box; its root entities stand in it. A transform is a 3x4
 * row-major matrix: rows x, y, z of [rotation*scale | translation]. */
#ifndef FTSPACE_PROTO_H
#define FTSPACE_PROTO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FRAMESPACE_SOCKET "framespace_app"
#define FT_PROTO_VERSION 1
#define FT_MAX_PACKET 4096

/* Limits for one app; the server refuses what goes past them (FT_EV_ERROR, then it hangs up). */
#define FT_MAX_SCENES 16
#define FT_MAX_ENTITIES 16384
#define FT_MAX_MESHES 4096
#define FT_MAX_TEXTURES 1024
#define FT_MAX_MATERIALS 4096
#define FT_MAX_BYTES (512u << 20)     /* meshes and textures together */
#define FT_MAX_TEXTURE_SIDE 4096
#define FT_MAX_MESH_VERTICES (1u << 22)
#define FT_MAX_MESH_PARTS 64
#define FT_MAX_MODEL_MATERIALS 64
#define FT_NAME 64

enum ft_type {
    /* app -> server */
    FT_HELLO = 1,
    FT_SCENE = 2,
    FT_SCENE_GONE = 3,
    FT_MESH = 4,
    FT_TEXTURE = 5,
    FT_MATERIAL = 6,
    FT_FREE = 7,
    FT_ENTITY = 8,
    FT_ENTITY_GONE = 9,
    FT_TRANSFORM = 10,
    FT_MODEL = 11,
    FT_INPUT = 12,
    FT_ENABLED = 13,
    FT_OPACITY = 14,
    FT_COMMIT = 15,
    FT_SCENE_SIZE = 16,
    FT_TRACK = 17,
    FT_WATCH_ACTIVITY = 18,  /* no body, only with FT_CAP_ACTIVITY */
    FT_DRAG_POSES = 19,      /* no body, opt into controller poses on immersive drags */
    FT_HANDS_STOP = 20,      /* struct ft_hands_stop, only with FT_CAP_HANDS_STOP */
    /* server -> app */
    FT_EV_WELCOME = 101,
    FT_EV_PLACED = 102,
    FT_EV_EVENT = 103,
    FT_EV_CLOSED = 104,
    FT_EV_ERROR = 105,
    FT_EV_TRACKED = 106,
    FT_EV_ACTIVITY = 107,
};

struct ft_head {
    uint16_t type;   /* enum ft_type */
    uint16_t pad;    /* FT_EV_WELCOME only: optional FT_CAP_* bits. Zero on older servers. */
    uint32_t size;   /* of what follows: the struct for the type */
};

struct ft_hello {
    uint32_t version;     /* FT_PROTO_VERSION */
    char app[FT_NAME];    /* the app's name, shown on its scenes' bars; NUL-ended */
};

enum ft_scene_kind { FT_WINDOW = 1, FT_VOLUME = 2, FT_IMMERSIVE = 3 };

/* A scene: a window or a volume, `size` metres (width, height, depth; a window's depth is how
 * far its content may stand out of it). The server places it in front of the viewer and
 * answers FT_EV_PLACED. A window's and a volume's sizes are at most 5 metres each way.
 *
 * An FT_IMMERSIVE scene is the room round the viewer (visionOS's mixed immersive space), up to 20
 * metres each way: its origin is on the floor beneath them as it opens, its -z the way they face.
 * It has no bar or close button, so the app closes it. */
struct ft_scene {
    uint32_t id;
    uint32_t kind;        /* enum ft_scene_kind */
    float size[3];
    char title[FT_NAME];
};

struct ft_scene_size {
    uint32_t id;
    float size[3];
};

struct ft_id {
    uint32_t id;
};

/* A mesh, with a memfd laid out as: float position[vertices][3], float normal[vertices][3],
 * float uv[vertices][2], uint32_t index[indices] (triangles), then struct ft_part[parts]. Every
 * index is below `vertices`, and the parts' triangles are within the indices. A part is drawn
 * with the material in the slot it names (FT_MODEL's materials). */
struct ft_mesh {
    uint32_t id;
    uint32_t vertices;
    uint32_t indices;     /* a multiple of 3 */
    uint32_t parts;       /* 1 to FT_MAX_MESH_PARTS */
};

struct ft_part {
    uint32_t first;       /* the first index */
    uint32_t count;       /* indices, a multiple of 3 */
    uint32_t slot;        /* which of the model's materials */
};

enum ft_texture_format { FT_RGBA8_SRGB = 1, FT_RGBA8_LINEAR = 2 };

/* A texture, with a memfd holding width x height RGBA pixels, rows top first. */
struct ft_texture {
    uint32_t id;
    uint32_t width, height;
    uint32_t format;      /* enum ft_texture_format */
};

enum ft_material_flags {
    FT_MAT_UNLIT = 1,         /* its own colour whatever the light */
    FT_MAT_DOUBLE_SIDED = 2,
    FT_MAT_BLEND = 4,         /* see-through by its opacity and alpha */
    FT_MAT_MASK = 8,          /* cut out where alpha is under `cutoff` */
    FT_MAT_TEXT = 16,         /* unlit label texture. Only send with FT_CAP_TEXT. */
    FT_MAT_KNOWN = 31,
};

/* A material: physically based lite. Each colour is linear; a texture id of 0 is none. The
 * metallic-roughness texture has roughness in G and metallic in B (glTF's layout). */
struct ft_material {
    uint32_t id;
    uint32_t flags;           /* enum ft_material_flags */
    float base[4];            /* linear RGB (as glTF; the SDK converts sRGB colours) and alpha, times base_tex */
    float emissive[3];        /* times emissive_tex */
    float metallic, roughness;
    float cutoff;
    float normal_scale;
    uint32_t base_tex, emissive_tex, normal_tex, mr_tex;
};

enum ft_free_kind { FT_FREE_MESH = 1, FT_FREE_TEXTURE = 2, FT_FREE_MATERIAL = 3 };

struct ft_free {
    uint32_t kind;            /* enum ft_free_kind */
    uint32_t id;
};

/* An entity in a scene, under `parent` (0: a root of the scene), at the identity until moved. */
struct ft_entity {
    uint32_t id;
    uint32_t scene;
    uint32_t parent;
    char name[FT_NAME];
};

struct ft_transform {
    uint32_t id;
    float m[12];
};

/* What an entity shows: a mesh (0: none) and the material for each of its slots. */
struct ft_model {
    uint32_t id;
    uint32_t mesh;
    uint32_t count;
    uint32_t materials[FT_MAX_MODEL_MATERIALS];
};

enum ft_input_flags {
    FT_IN_TARGET = 1,         /* taps and drags on it and its children go to the app (InputTargetComponent) */
    FT_IN_HOVER = 2,          /* the server lights it and what's under it up while that's looked at or pointed at (HoverEffectComponent) */
    FT_IN_COLLISION = 4,      /* it can be hit, within its box (CollisionComponent) */
    /* what it's hit as, when not its whole box (one of these, or none) */
    FT_IN_ROUND = 8,          /* the ball (or stretched ball) that fits its box */
    FT_IN_CAPSULE = 16,       /* the upright capsule that fits its box */
    FT_IN_MESH = 32,          /* its mesh's own triangles */
    FT_IN_KNOWN = 63,
};

/* How an entity takes input. Its box, in its own space, is `centre` +- `half`; all of `half` 0
 * is the box round its mesh. Something hit goes to the app when it, or an entity it is under,
 * is an input target; the event names the entity hit. */
struct ft_input {
    uint32_t id;
    uint32_t flags;           /* enum ft_input_flags */
    float centre[3];
    float half[3];
};

struct ft_enabled {
    uint32_t id;
    uint32_t on;              /* 0: it and its children aren't drawn or hit */
};

struct ft_opacity {
    uint32_t id;
    float opacity;            /* 0 to 1, times its parent's */
};

enum ft_track_flags {
    FT_TRACK_HEAD = 1,        /* where the headset is */
    FT_TRACK_HANDS = 2,       /* ...and the hands */
    FT_TRACK_KNOWN = 3,
};

/* What the app wants to be told with FT_EV_TRACKED from now on (0: nothing). It needs no commit,
 * and nothing is told while the app has no FT_IMMERSIVE scene. */
struct ft_track {
    uint32_t flags;           /* enum ft_track_flags */
};

/* Whether the wearer's drawn hands stop at the app's solid things (a fingertip resting on a block,
 * a fist round a handle) or go through them as tracked. On until an app says otherwise; it may say
 * so again at any time. Only the drawn hands: input goes by the tracked hand either way. */
struct ft_hands_stop {
    uint32_t on;              /* 1 or 0 */
};

/* ---- server -> app ---- */

/* Version 1 readers ignore the header padding. A capability never changes the body size. */
#define FT_CAP_TEXT 1u
#define FT_CAP_ACTIVITY 2u
#define FT_CAP_DRAG_POSES 4u
#define FT_CAP_HANDS_STOP 8u

/* Sent once on subscription and on transitions. No identity or scene details. */
struct ft_ev_activity {
    uint32_t active;
};

struct ft_ev_welcome {
    uint32_t version;
};

/* Where a scene stands: its own space -> the room (SteamVR's standing space). */
struct ft_ev_placed {
    uint32_t scene;
    float pose[12];
    float size[3];
};

enum ft_event_kind { FT_TAP = 1, FT_DRAG_BEGIN = 2, FT_DRAG_CHANGE = 3, FT_DRAG_END = 4, FT_PRESS = 5, FT_RELEASE = 6 };
enum ft_event_source {
    FT_SRC_GAZE_PINCH = 1,
    FT_SRC_CONTROLLER = 2,    /* a laser */
    FT_SRC_TOUCH = 3,         /* a fingertip or palm in it */
    FT_SRC_PINCH = 4,         /* a hand pinching right at it */
};

/* A tap or a drag on an input target, between a press and its release (every press has one, before
 * the tap or the drag's end; a press let go of any other way has only that). `local`: where it was hit, in the entity's space (for a
 * drag, the entity and scene as they stood at its press, to its end); `point`: the same in the
 * scene's space. A drag's `translation` is how far the hit point has
 * moved since it began, in the scene's space. `gesture` is the same from a drag's beginning to
 * its end. */
struct ft_ev_event {
    uint32_t scene;
    uint32_t entity;
    uint32_t kind;            /* enum ft_event_kind */
    uint32_t source;          /* enum ft_event_source */
    uint32_t gesture;
    float local[3];
    float point[3];
    float translation[3];
    /* Optional trailing scene-space controller matrix. Omitted for old
     * clients, ordinary points, bare hands, taps and non-immersive scenes.
     * A zero matrix in the decoded event means there is no device pose. */
    float device[12];
};

#define FT_HAND_JOINTS 21

/* A joint: where it is, and its turn as a quaternion (x, y, z, w). A joint's -z runs along the bone
 * that starts at it, toward the fingertip, its +y out of the back of the hand (OpenXR's axes); a
 * fingertip has its last bone's. The wrist's -z points at the middle knuckle. */
struct ft_joint {
    float p[3];
    float q[4];
};

/* A hand: its wrist (0), then four joints a finger from its root to its tip, the thumb (1 to 4)
 * first and the little finger (17 to 20) last, as MediaPipe numbers them. */
struct ft_hand {
    uint32_t tracked;         /* 0: not seen now, and nothing else here means anything */
    float velocity[3];        /* the palm's, metres a second */
    float elbow[3];           /* a guess: the cameras don't see it as a joint */
    float radius[FT_HAND_JOINTS];
    struct ft_joint joint[FT_HAND_JOINTS];
};

/* The viewer, in the app's immersive scene's own space: to an app that asked (FT_TRACK), each time
 * the cameras have seen the hands again. One that's slow to read is sent only the newest. */
struct ft_ev_tracked {
    uint32_t scene;
    uint32_t flags;           /* enum ft_track_flags: which of these it has */
    uint64_t head_ns;         /* CLOCK_MONOTONIC: when the headset was there */
    uint64_t hands_ns;        /* ...and when the hands were there: the cameras saw them, or (model hands) as drawn by then */
    float head[12];           /* the headset's own space (-z ahead) -> the scene's */
    struct ft_hand hand[2];   /* left, right */
    uint64_t hands_late_ns;   /* how old the hands the viewer sees are, as they see them */
};

struct ft_ev_error {
    uint32_t code;            /* the message type it was about */
    char text[200];
};

#ifdef __cplusplus
}
#endif

#endif
