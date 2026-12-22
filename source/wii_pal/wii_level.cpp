/*
 * wii_level.cpp
 *
 * Byte-swaps a level file after it is loaded. The files are built on a
 * little-endian machine, the Wii is big-endian, and the game reads most of
 * the tables as plain structures.
 *
 * Fields that the game copies straight into GPU packets as raw bytes (the
 * UV pairs and the colour tables) stay as they are. The CLUT and texture
 * page words are swapped, because the renderer reads those as 16-bit
 * values.
 */

#include "system/global.h"
#include <DStructs.h>
#include "wii_pal/wii_endian.h"
#include "wii_pal/wii_level.h"

#ifdef _WII_PORT

static inline void sw16(u16 &v) { v = wii_le16(v); }
static inline void sw16(s16 &v) { v = (s16)wii_le16((u16)v); }
static inline void sw32(u32 &v) { v = wii_le32(v); }
static inline void sw32(int &v) { v = (int)wii_le32((u32)v); }

static void swapThingPoints(u16 *p, int count)
{
    for (int i = 0; i < count * 2; i++)
        sw16(p[i]);
}

static void swapLayerHdr(sLayerHdr *h)
{
    sw32(h->Type);
    sw32(h->SubType);
    sw32(h->Width);
    sw32(h->Height);
}

static void swapTileLayer(u8 *base, u32 ofs)
{
    if (!ofs) return;
    sLayerHdr *h = (sLayerHdr *)(base + ofs);
    swapLayerHdr(h);
    u16 *map = (u16 *)(h + 1);
    int n = h->Width * h->Height;
    for (int i = 0; i < n; i++)
        sw16(map[i]);
}

static void swapShadeLayer(u8 *base, u32 ofs, u32 end)
{
    if (!ofs) return;
    sLayerHdr *h = (sLayerHdr *)(base + ofs);
    swapLayerHdr(h);
    sLayerShadeHdr *s = (sLayerShadeHdr *)(h + 1);
    sw16(s->BandCount);
    sw16(s->GfxCount);
    u32 *lists = (u32 *)&s->TypeList;
    sw32(lists[0]);
    sw32(lists[1]);

    sLayerShadeBackGfxType *types = (sLayerShadeBackGfxType *)((u8 *)h + lists[0]);
    sLayerShadeBackGfx     *gfx   = (sLayerShadeBackGfx *)((u8 *)h + lists[1]);

    for (int i = 0; i < s->GfxCount; i++) {
        sw16(gfx[i].Type);
        sw16(gfx[i].Trans);
        sw16(gfx[i].PosX);
        sw16(gfx[i].PosY);
    }
    /* The type list is the last thing in this layer, so its length is the
       gap up to the next layer. */
    u32 typePos = (u32)((u8 *)types - base);
    int typeCount = (end > typePos) ? (int)((end - typePos) / sizeof(sLayerShadeBackGfxType)) : 0;
    for (int i = 0; i < typeCount; i++) {
        sw16(types[i].TPage);
        sw16(types[i].Clut);
    }
}

static void swapRgbLayer(u8 *base, u32 ofs)
{
    if (!ofs) return;
    sLayerHdr *h = (sLayerHdr *)(base + ofs);
    swapLayerHdr(h);
    sLayerRGBHdr *r = (sLayerRGBHdr *)(h + 1);
    sw32(r->RGBMap);
    sw32(r->RGBTable);
}

static void swapCollisionLayer(u8 *base, u32 ofs)
{
    if (!ofs) return;
    swapLayerHdr((sLayerHdr *)(base + ofs));
}

static u8 *thingStart(u8 *base, u32 ofs, int &count)
{
    sThingHdr *h = (sThingHdr *)(base + ofs);
    sw16(h->Count);
    sw16(h->Pad);
    count = h->Count;
    return (u8 *)(h + 1);
}

static void swapActors(u8 *base, u32 ofs)
{
    if (!ofs) return;
    int n;
    u8 *p = thingStart(base, ofs, n);
    while (n--) {
        sThingActor *a = (sThingActor *)p;
        sw16(a->Type); sw16(a->Health); sw16(a->AttackStrength);
        sw16(a->Speed); sw16(a->TurnRate);
        p += sizeof(sThingActor);
        swapThingPoints((u16 *)p, a->PointCount);
        p += a->PointCount * 4;
    }
}

static void swapItems(u8 *base, u32 ofs)
{
    if (!ofs) return;
    int n;
    sThingItem *it = (sThingItem *)thingStart(base, ofs, n);
    for (int i = 0; i < n; i++) {
        sw16(it[i].Type); sw16(it[i].Pad);
        sw16(it[i].Pos.X); sw16(it[i].Pos.Y);
    }
}

static void swapPlatforms(u8 *base, u32 ofs)
{
    if (!ofs) return;
    int n;
    u8 *p = thingStart(base, ofs, n);
    while (n--) {
        sThingPlatform *t = (sThingPlatform *)p;
        sw16(t->Gfx); sw16(t->Type); sw16(t->Speed);
        sw16(t->TurnRate); sw16(t->Param0);
        p += sizeof(sThingPlatform);
        swapThingPoints((u16 *)p, t->PointCount);
        p += t->PointCount * 4;
    }
}

static void swapTriggers(u8 *base, u32 ofs)
{
    if (!ofs) return;
    int n;
    sThingTrigger *t = (sThingTrigger *)thingStart(base, ofs, n);
    for (int i = 0; i < n; i++) {
        sw16(t[i].Type);
        sw16(t[i].Pos.X);        sw16(t[i].Pos.Y);
        sw16(t[i].TargetPos.X);  sw16(t[i].TargetPos.Y);
        sw16(t[i].TargetSize.X); sw16(t[i].TargetSize.Y);
        sw16(t[i].Val0);         sw16(t[i].Val1);
    }
}

static void swapFx(u8 *base, u32 ofs)
{
    if (!ofs) return;
    int n;
    sThingFX *f = (sThingFX *)thingStart(base, ofs, n);
    for (int i = 0; i < n; i++) {
        sw16(f[i].Type); sw16(f[i].Speed);
        sw16(f[i].Pos.X);  sw16(f[i].Pos.Y);
        sw16(f[i].Size.X); sw16(f[i].Size.Y);
    }
}

static void swapHazards(u8 *base, u32 ofs)
{
    if (!ofs) return;
    int n;
    u8 *p = thingStart(base, ofs, n);
    while (n--) {
        sThingHazard *t = (sThingHazard *)p;
        sw16(t->Gfx); sw16(t->Type); sw16(t->Health);
        sw16(t->AttackStrength); sw16(t->Speed);
        sw16(t->TurnRate); sw16(t->Respawn);
        p += sizeof(sThingHazard);
        swapThingPoints((u16 *)p, t->PointCount);
        p += t->PointCount * 4;
    }
}

void wii_swap_level(void *file, unsigned int fileSize)
{
    u8 *base = (u8 *)file;
    sLevelHdr *h = (sLevelHdr *)file;

    /* Header: 12 offsets, the start position, 7 more offsets. */
    u32 *w = (u32 *)h;
    for (int i = 0; i < 12; i++) sw32(w[i]);
    sw16(h->PlayerStartX);
    sw16(h->PlayerStartY);
    u32 *p = (u32 *)&h->ElemBank2d;
    for (int i = 0; i < 7; i++) sw32(p[i]);

    u32 ofsModel = (u32)h->ModelList;
    u32 ofs2d    = (u32)h->ElemBank2d;
    u32 ofs3d    = (u32)h->ElemBank3d;
    u32 ofsTri   = (u32)h->TriList;
    u32 ofsQuad  = (u32)h->QuadList;
    u32 ofsVtx   = (u32)h->VtxList;
    u32 ofsIdx   = (u32)h->VtxIdxList;

    swapShadeLayer(base, h->BackLayer, h->MidLayer);
    swapTileLayer(base, h->MidLayer);
    swapTileLayer(base, h->ActionLayer);
    swapTileLayer(base, h->ForeLayer);
    swapCollisionLayer(base, h->CollisionLayer);
    swapRgbLayer(base, h->RGBLayer);

    swapActors(base, h->ActorList);
    swapItems(base, h->ItemList);
    swapPlatforms(base, h->PlatformList);
    swapTriggers(base, h->TriggerList);
    swapFx(base, h->FXList);
    swapHazards(base, h->HazardList);

    /* Model list: ElemID, Pad, then four 16-bit bounding box values. */
    {
        sModel *m = (sModel *)(base + ofsModel);
        int n = (ofs2d - ofsModel) / sizeof(sModel);
        for (int i = 0; i < n; i++) {
            sw16(m[i].ElemID); sw16(m[i].Pad);
            sw16(m[i].BBox.XMin); sw16(m[i].BBox.YMin);
            sw16(m[i].BBox.XMax); sw16(m[i].BBox.YMax);
        }
    }

    /* 2D elements: only the CLUT is read as a number. The texture page word
       is a ready-made GPU draw-mode word and keeps its byte order. */
    {
        sElem2d *e = (sElem2d *)(base + ofs2d);
        int n = (ofs3d - ofs2d) / sizeof(sElem2d);
        for (int i = 0; i < n; i++)
            sw16(e[i].Clut);
    }

    {
        sElem3d *e = (sElem3d *)(base + ofs3d);
        int n = (ofsTri - ofs3d) / sizeof(sElem3d);
        for (int i = 0; i < n; i++) {
            sw16(e[i].TriStart);  sw16(e[i].TriCount);
            sw16(e[i].QuadStart); sw16(e[i].QuadCount);
            sw16(e[i].VtxIdxStart); sw16(e[i].VtxTriCount);
        }
    }

    {
        sTri *t = (sTri *)(base + ofsTri);
        int n = (ofsQuad - ofsTri) / sizeof(sTri);
        for (int i = 0; i < n; i++) {
            sw16(t[i].P0); sw16(t[i].P1); sw16(t[i].P2);
            sw16(t[i].Clut); sw16(t[i].TPage);
            sw16(t[i].OTOfs);
        }
    }

    {
        sQuad *q = (sQuad *)(base + ofsQuad);
        int n = (ofsVtx - ofsQuad) / sizeof(sQuad);
        for (int i = 0; i < n; i++) {
            sw16(q[i].P0); sw16(q[i].P1); sw16(q[i].P2); sw16(q[i].P3);
            sw16(q[i].Clut); sw16(q[i].TPage);
            sw16(q[i].OTOfs);
        }
    }

    {
        sVtx *v = (sVtx *)(base + ofsVtx);
        int n = (ofsIdx - ofsVtx) / sizeof(sVtx);
        for (int i = 0; i < n; i++) {
            sw16(v[i].vx); sw16(v[i].vy); sw16(v[i].vz); sw16(v[i].rgb);
        }
    }

    {
        u16 *ix = (u16 *)(base + ofsIdx);
        int n = (fileSize > ofsIdx) ? (fileSize - ofsIdx) / 2 : 0;
        for (int i = 0; i < n; i++)
            sw16(ix[i]);
    }
}

#endif /* _WII_PORT */
