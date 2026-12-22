/*
 * psyq_mock/gtemac.h
 *
 * Matrix-level GTE macros built on the register file in libgte.h.
 *
 * Independent implementation written from how the game uses the API.
 * Contains no Sony code.
 */
#ifndef PSYQ_MOCK_GTEMAC_H
#define PSYQ_MOCK_GTEMAC_H

#include <libgte.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Load the 3x3 rotation matrix into control registers 0-4. The hardware
 * packs two 16-bit entries per register: R11R12, R13R21, R22R23, R31R32,
 * then R33 alone.
 */
static inline int psyq_pack_pair(int lo, int hi)
{
    return (int)(((unsigned int)(unsigned short)hi << 16) |
                  (unsigned int)(unsigned short)lo);
}

static inline void psyq_set_rot_matrix(const MATRIX *m)
{
    PSYQ_GTE_CR(PSYQ_CR_R11R12) = psyq_pack_pair(m->m[0][0], m->m[0][1]);
    PSYQ_GTE_CR(PSYQ_CR_R13R21) = psyq_pack_pair(m->m[0][2], m->m[1][0]);
    PSYQ_GTE_CR(PSYQ_CR_R22R23) = psyq_pack_pair(m->m[1][1], m->m[1][2]);
    PSYQ_GTE_CR(PSYQ_CR_R31R32) = psyq_pack_pair(m->m[2][0], m->m[2][1]);
    PSYQ_GTE_CR(PSYQ_CR_R33)    = m->m[2][2];
}

#define gte_SetRotMatrix(r)     psyq_set_rot_matrix((const MATRIX *)(r))

/* Translation vector into control registers 5-7. */
static inline void psyq_set_trans_matrix(const MATRIX *m)
{
    PSYQ_GTE_CR(PSYQ_CR_TRX) = (int)m->t[0];
    PSYQ_GTE_CR(PSYQ_CR_TRY) = (int)m->t[1];
    PSYQ_GTE_CR(PSYQ_CR_TRZ) = (int)m->t[2];
}

#define gte_SetTransMatrix(r)   psyq_set_trans_matrix((const MATRIX *)(r))

#ifdef __cplusplus
}
#endif

#endif /* PSYQ_MOCK_GTEMAC_H */
