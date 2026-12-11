/* Rigid bodies for RealityKit's physics and collisions: a small C face on Jolt Physics (build.sh
 * fetches and builds it). A world is one simulation; everything in it is in metres, seconds and
 * kilograms, in one space, and runs on the thread that calls it.
 *
 * A body is known by the id the app gives it. A static one stays, a kinematic one goes where it's
 * carried and pushes what it meets, and a dynamic one falls and is pushed. A sensor only tells of
 * what it touches. Turns are quaternions (x, y, z, w). */
#ifndef FTSPACE_PHYSICS_H
#define FTSPACE_PHYSICS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ftp_world ftp_world;

ftp_world *ftp_world_new(const float gravity[3]);
void ftp_world_free(ftp_world *w);
void ftp_gravity(ftp_world *w, const float gravity[3]);

enum ftp_kind { FTP_BOX = 1, FTP_BALL = 2, FTP_CAPSULE = 3, FTP_HULL = 4, FTP_MESH = 5 };

/* A piece of a body's shape. The sizes: a box's half width, height and depth; a ball's radius; an
 * upright capsule's radius and the half length of its straight part. A hull is round `points`; a
 * mesh is the triangles `indices` picks from them, which only still and carried bodies can be (a
 * dynamic body takes the hull round it). */
struct ftp_shape {
    uint32_t kind;             /* enum ftp_kind */
    float size[3];
    float pos[3], rot[4];      /* in the body's space */
    const float *points;
    uint32_t point_count;
    const uint32_t *indices;
    uint32_t index_count;
};

enum ftp_motion { FTP_STATIC = 0, FTP_KINEMATIC = 1, FTP_DYNAMIC = 2 };

enum ftp_lock { FTP_MOVE_X = 1, FTP_MOVE_Y = 2, FTP_MOVE_Z = 4, FTP_TURN_X = 8, FTP_TURN_Y = 16, FTP_TURN_Z = 32 };

struct ftp_body {
    uint64_t id;
    uint32_t motion;           /* enum ftp_motion */
    uint32_t sensor;
    uint32_t group, mask;      /* two bodies meet when each one's group is in the other's mask */
    float mass;
    float friction, restitution;
    float linear_damping, angular_damping;
    float gravity;             /* how much of the world's it feels */
    uint32_t locks;            /* enum ftp_lock: how it can't move */
    uint32_t continuous;       /* checked along its way, not only where it ends up */
    float pos[3], rot[4];
    const struct ftp_shape *shapes;
    uint32_t shape_count;      /* 0: it meets nothing */
};

/* Adds a body, or makes the one with that id anew: it goes on at its speed, and with whom it was
 * touching. */
void ftp_add(ftp_world *w, const struct ftp_body *b);
/* Gone: whoever it touched is told by the next step. */
void ftp_remove(ftp_world *w, uint64_t id);
void ftp_set_motion(ftp_world *w, uint64_t id, uint32_t motion);
/* There at once, going on at its speed. */
void ftp_place(ftp_world *w, uint64_t id, const float pos[3], const float rot[4]);
/* A kinematic body: there by the end of the next step, which is `dt` long. */
void ftp_carry(ftp_world *w, uint64_t id, const float pos[3], const float rot[4], float dt);
void ftp_set_velocity(ftp_world *w, uint64_t id, const float linear[3], const float angular[3]);

enum ftp_push_kind { FTP_FORCE = 1, FTP_TORQUE = 2, FTP_IMPULSE = 3, FTP_TURN_IMPULSE = 4 };
/* Forces last one step. `at`: where, or NULL for the middle of its mass. */
void ftp_push(ftp_world *w, uint64_t id, uint32_t kind, const float v[3], const float *at);

void ftp_step(ftp_world *w, float dt);

/* A body the last step moved. */
struct ftp_moved {
    uint64_t id;
    float pos[3], rot[4];
    float linear[3], angular[3];
};
/* How many moved, and the first `cap` of them. */
uint32_t ftp_moves(const ftp_world *w, struct ftp_moved *out, uint32_t cap);

enum ftp_phase { FTP_BEGAN = 1, FTP_UPDATED = 2, FTP_ENDED = 3 };

/* Two bodies touching, in the last step. */
struct ftp_contact {
    uint64_t a, b;
    uint32_t phase;            /* enum ftp_phase */
    float pos[3];
    float impulse;             /* newton seconds: a guess, and 0 where one only senses */
};
uint32_t ftp_contacts(const ftp_world *w, struct ftp_contact *out, uint32_t cap);

struct ftp_hit {
    uint64_t id;
    float pos[3], normal[3];
    float at;                  /* 0 to 1 of the way */
};
/* What a line meets, nearest first, of the bodies with a group in `mask`. */
uint32_t ftp_ray(const ftp_world *w, const float from[3], const float to[3], uint32_t mask, struct ftp_hit *out, uint32_t cap);

#ifdef __cplusplus
}
#endif

#endif
