// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// ri_fastblit.cpp -- OURS (ALF bring-up, sflibopenvgrefimpl_alf only): a straight-blit fast path for vgDrawImage.
//
// Hitchcock's VG canvas gc draws every window as a series of vgDrawImage(texture) with scale +-1 and an integer translation (the dominant canvas
// opcodes are BitBlt / BitBltMasked). The reference RI draws each of them through its generic scanline rasteriser + PixelPipe: per sample
// float colour maths -- a frame of hundreds of blits takes tens of seconds on this board (boot 777: the display swapped 8 frames in minutes).
// When the transformation is exactly a pixel-aligned flip/translate, no masking / colour transform, normal image mode, blend SRC or SRC_OVER and both
// pixels are 8-bit-per-channel 32-bit values, the result is one integer blend per pixel in the destination's own (premultiplied sRGB) space -- which is
// what PixelPipe computes after converting the source to the destination format. Anything else returns false and the caller takes the reference path.
//
// Hooked in from the corrected copy of riApi.cpp (drawImage()).
#include "riDefs.h"
#define private public
#define protected public
#include "openvg.h"
#include "egl.h"
#include "riContext.h"
#include "riImage.h"
#include "riMath.h"
#include "riPath.h"
#include "riPixelPipe.h"
#undef private
#undef protected
#include <e32std.h>
#include <e32debug.h>
#include <hal.h>
#include "../sfopenvg_board/ph_scratch.h"	// staging buffers: one cached block, no per-upload commit/decommit
// VG handles (the paint, the path) -> objects: the LP64 build's handles are 32-bit window offsets (lp64_helpers.h)
#ifndef PHE_WSP
#define PHE_WSP(h) ((void*)(h))
#endif
// per-draw timing (an exec per User::FastCounter: ~10% of alfredserver in a game) only in ALF_TIMING builds
#ifndef PH_FB_NOW
#ifdef PH_RI_TIMING
#define PH_FB_NOW() User::FastCounter()
#else
#define PH_FB_NOW() 0u
#endif
#endif
// floor(n / 255) for n < 65535 (exact; every blend term here is at most 255*255+127): no division call on ARMv5
static inline unsigned PhDiv255(unsigned n) { return (n + 1 + (n >> 8)) >> 8; }

namespace OpenVGRI
{
void PhvgCpuAccess(const Surface* aS, bool aWrite);	// riPhvg.cpp
bool PhvgSurfaceGpu(const Surface* aS);			// riPhvg.cpp (O4b)
unsigned PhvgImgGen(const void* aImg);		// riPhvg.cpp: write generation of an Image (its 64-way slot)
const unsigned* PhvgPerf();				// riPhvg.cpp: 0 surface uploads, 1 ticks, 2 readbacks, 3 ticks, 4 DrawImage calls, 5 round-trip ticks, 6 misses
const unsigned* PhvgFillStats();			// riPhvg.cpp: path fills 0 GPU, 1 coverage, 2 scissor, 3 surface, 4 paint, 5 GPU failed
bool PhvgImageResident(const Image* aImg);		// riPhvg.cpp (O5): the GPU holds this image's current content
int PhvgDrawResident(Surface* aS, const Image* aSrc, const float* aM, int aBlendSrc, const float* aMul, const int* aRects, int aN);
void PhvgImageCpuAccess(const Image* aImg, bool aWrite);	// riPhvg.cpp (O5): read a GPU-ahead image back before the CPU reads it
int PhvgDrawImage(Surface* aS, const void* aKey, int aIw, int aIh, unsigned aHash, const float* aM, int aBlendSrc,
                  const float* aMul, const int* aRects, int aN, const unsigned char* aPixels);

static inline TInt PhRound(RIfloat v) { return (TInt)(v >= 0 ? v + 0.5f : v - 0.5f); }
static inline RIfloat PhAbs(RIfloat v) { return v < 0 ? -v : v; }
static inline TInt PhCeil(RIfloat v) { const TInt i = (TInt)v; return (RIfloat)i < v ? i + 1 : i; }

// Union of the scissor rectangles on row y, clipped to [xa,xb): sorted, merged, non-overlapping spans (the scissor is the UNION of its rectangles).
static const int KMaxClips = 128;
static int PhRowSpans(const Rectangle* clips, int n, int y, int xa, int xb, int (*sp)[2])
	{
	int ns = 0;
	for (int i = 0; i < n; i++)
		{
		const Rectangle& r = clips[i];
		if (y < r.y || y >= r.y + r.height)
			continue;
		int a = r.x > xa ? r.x : xa, b = r.x + r.width < xb ? r.x + r.width : xb;
		if (b <= a)
			continue;
		int k = ns++;
		while (k > 0 && sp[k - 1][0] > a)
			{ sp[k][0] = sp[k - 1][0]; sp[k][1] = sp[k - 1][1]; k--; }
		sp[k][0] = a; sp[k][1] = b;
		}
	int m = 0;
	for (int i = 0; i < ns; i++)
		{
		if (m > 0 && sp[i][0] <= sp[m - 1][1])
			{ if (sp[i][1] > sp[m - 1][1]) sp[m - 1][1] = sp[i][1]; }
		else
			{ sp[m][0] = sp[i][0]; sp[m][1] = sp[i][1]; m++; }
		}
	return m;
	}

// disjoint rectangles (x,y,w,h) covering the union of the clip rectangles inside bnd: y bands, merged x spans per band
static int PhBandRects(const Rectangle* clips, int n, const Rectangle& bnd, int (*out)[4], int maxOut)
	{
	int ys[2 * KMaxClips + 2];
	int ny = 0;
	ys[ny++] = bnd.y; ys[ny++] = bnd.y + bnd.height;
	for (int i = 0; i < n; i++)
		{
		const int a = clips[i].y, b = clips[i].y + clips[i].height;
		if (a > bnd.y && a < bnd.y + bnd.height) ys[ny++] = a;
		if (b > bnd.y && b < bnd.y + bnd.height) ys[ny++] = b;
		}
	for (int i = 1; i < ny; i++)
		{
		const int v = ys[i];
		int k = i;
		while (k > 0 && ys[k - 1] > v) { ys[k] = ys[k - 1]; k--; }
		ys[k] = v;
		}
	int sp[KMaxClips][2];
	int no = 0;
	for (int i = 0; i + 1 < ny; i++)
		{
		if (ys[i + 1] <= ys[i])
			continue;
		const int ns = PhRowSpans(clips, n, ys[i], bnd.x, bnd.x + bnd.width, sp);
		for (int j = 0; j < ns; j++)
			{
			if (no >= maxOut)
				return -1;
			out[no][0] = sp[j][0]; out[no][1] = ys[i]; out[no][2] = sp[j][1] - sp[j][0]; out[no][3] = ys[i + 1] - ys[i];
			no++;
			}
		}
	return no;
	}

static TUint PhHashWords(const RIuint8* base, int rows, int rowBytes, int stride)
	{
	TUint h1 = 2166136261u, h2 = 0x9e3779b9u;
	for (int y = 0; y < rows; y++)
		{
		const RIuint8* p = base + y * stride;
		int i = 0;
		if (((TUint)p & 3) == 0)
			{
			const TUint* q = (const TUint*)p;
			const int nw = rowBytes >> 2;
			int k = 0;
			for (; k + 2 <= nw; k += 2)
				{
				h1 = (h1 ^ q[k]) * 16777619u;
				h2 = (h2 ^ q[k + 1]) * 2246822519u;
				}
			if (k < nw)
				h1 = (h1 ^ q[k++]) * 16777619u;
			i = k << 2;
			}
		for (; i < rowBytes; i++)
			h1 = (h1 ^ p[i]) * 16777619u;
		h1 ^= h1 >> 15;
		}
	return h1 ^ (h2 * 31u);
	}

// content hash of a source image, validated by its write generation: an image the RI owns can only change through the RI (every Image / Surface write bumps
// the generation of the Image written), so while its generation is the one the hash was taken at, the stored hash is still right. Images over client memory (m_ownsData false) are hashed every time.
struct PhHashRec { const Image* iImg; TInt iW, iH, iFmt; TUint iHash; TUint iEpoch; };
static PhHashRec gHashRec[64];
static TUint gHashSkips, gHashFull;
static TUint PhImageHash(Image* img, int w, int h)
	{
	// a child image shares its root's pixels: a write through the root or another child changes it too
	const Image* root = img;
	while (root->m_parent)
		root = root->m_parent;
	const TUint ep = PhvgImgGen(img) + (root != img ? PhvgImgGen(root) * 2654435761u : 0u);
	const int fmt = (int)img->m_desc.internalFormat;
	PhHashRec& r = gHashRec[((TUint)img >> 4) & 63];
	if (img->m_ownsData && r.iImg == img && r.iW == w && r.iH == h && r.iFmt == fmt && r.iEpoch == ep)
		{
		++gHashSkips;
		return r.iHash;
		}
	const int bppBytes = img->m_desc.bitsPerPixel / 8;
	const TUint hash = PhHashWords(img->m_data + img->m_storageOffsetY * img->m_stride + img->m_storageOffsetX * bppBytes, h, w * bppBytes, img->m_stride)
		^ (TUint)(fmt * 2654435761u);
	r.iImg = img; r.iW = w; r.iH = h; r.iFmt = fmt; r.iHash = hash; r.iEpoch = ep;
	++gHashFull;
	return hash;
	}

static TUint gGpuImg, gGpuImgDecl, gGpuFill, gGpuFillDecl;
static TUint gHashTicks, gConvTicks;
static void PhGpuReport()
	{
	const TUint n = gGpuImg + gGpuImgDecl + gGpuFill + gGpuFillDecl;
	if ((n & 127) == 1)
		{
		static TInt freq;
		if (!freq) HAL::Get(HAL::EFastCounterFrequency, freq);
		const TUint* p = PhvgPerf();
		#define PHMS(t) ((TUint)((TUint64)(t) * 1000 / freq))
		RDebug::Printf("PH: alf: RI gpu: images %u (declined %u), rect fills %u (declined %u)", gGpuImg, gGpuImgDecl, gGpuFill, gGpuFillDecl);
		RDebug::Printf("PH: alf: RI gpu perf ms: hash %u (full %u, skipped %u) convert %u | surface upload %u (x%u) readback %u (x%u) | draw calls %u (x%u, %u misses)",
			PHMS(gHashTicks), gHashFull, gHashSkips, PHMS(gConvTicks), PHMS(p[1]), p[0], PHMS(p[3]), p[2], PHMS(p[5]), p[4], p[6]);
		const TUint* fs = PhvgFillStats();
		RDebug::Printf("PH: alf: RI gpu path fills: gpu %u | cpu: coverage %u scissor %u surface %u paint %u gpu-failed %u",
			fs[0], fs[1], fs[2], fs[3], fs[4], fs[5]);
		}
	}

static TUint gFillDeny[12];		// 0 modes!=fill 1 mask/xform 2 blend 3 paint 4 no drawable/samples 5 dst format 6 not a rect path 7 shear 8 fractional 9 scissor overlap/count
static TUint gFillCalls;
static TUint gTimeTicks[3], gTimeN[3];	// 0 drawImage, 1 drawPath, 2 vgClear: total time INSIDE the RI call
static TUint gDeny[10];		// 0 masking/colour transform, 1 image mode, 2 blend, 3 matrix, 4 fractional, 5 format, 6 overlap, 7 paint, 8 samples, 9 other
static TUint gPrevDeny[10], gPrevFill[12];
// every RI call slower than 80 ms is logged with the fast-path refusals that happened during it (empty = the call was taken by a fast path, i.e. it was just big)
// OURS (timing builds): thread CPU time across the same calls; wall >> CPU = the call blocks
static TInt64 gCpuMark, gCpuUs[3];
TUint32 gPhDrawSplit[3];
extern TUint gPhSlowPix, gPhSlowWhy, gPhFillStat[5];	// drawPath: tessellate / rasterise / stroke ticks of the current call (riApi_ph.cpp)
void PhRiCpuMark()
	{
	TTimeIntervalMicroSeconds c;
	gPhDrawSplit[0] = gPhDrawSplit[1] = gPhDrawSplit[2] = 0; gPhSlowPix = gPhSlowWhy = 0; gPhFillStat[0] = gPhFillStat[1] = gPhFillStat[2] = gPhFillStat[3] = gPhFillStat[4] = 0;
	if (RThread().GetCpuTime(c) == KErrNone) gCpuMark = c.Int64();
	}
void PhRiTimeAdd(int kind, TUint ticks)
	{
	static TInt freq;
	if (!freq) HAL::Get(HAL::EFastCounterFrequency, freq);
	gTimeTicks[kind] += ticks; ++gTimeN[kind];
	{ TTimeIntervalMicroSeconds c; if (gCpuMark && RThread().GetCpuTime(c) == KErrNone) gCpuUs[kind] += c.Int64() - gCpuMark; gCpuMark = 0; }
	const TUint ms = (TUint)((TUint64)ticks * 1000 / freq);
	if (ms >= 80)
		{
		static TUint slow;
		if (++slow <= 200)
			{
			TBuf8<96> d;
			for (int i = 0; i < 10; i++) if (gDeny[i] != gPrevDeny[i]) d.AppendFormat(_L8("img%d "), i);
			for (int i = 0; i < 12; i++) if (gFillDeny[i] != gPrevFill[i]) d.AppendFormat(_L8("rect%d "), i);
			RDebug::Printf("PH: alf: RI slow call: %s %u ms (n=%u) tessellate %u fill %u stroke %u ms, float-path pixels %u (last 0x%08x), gpu-try %u ms, edges %u rows %u coverage evals %u pixels %u, refusals during it: %S", kind == 0 ? "drawImage" : kind == 1 ? "drawPath" : "vgClear", ms, gTimeN[kind], (TUint)((TUint64)gPhDrawSplit[0] * 1000 / freq), (TUint)((TUint64)gPhDrawSplit[1] * 1000 / freq), (TUint)((TUint64)gPhDrawSplit[2] * 1000 / freq), gPhSlowPix, gPhSlowWhy, (TUint)((TUint64)gPhFillStat[0] * 1000 / freq), gPhFillStat[1], gPhFillStat[2], gPhFillStat[3], gPhFillStat[4], &d);
			}
		}
	for (int i = 0; i < 10; i++) gPrevDeny[i] = gDeny[i];
	for (int i = 0; i < 12; i++) gPrevFill[i] = gFillDeny[i];
	}
// OURS (perf 2026-10-26): which paths does ALF draw, how often and from where. Keyed by (path, caller); every 256 vgDrawPath
// calls the 8 most expensive entries since the last report are printed and the table restarts. tx/ty = the path's translation
// on its target; caller = the return address into the ALF renderer (symbolise against the ROM map).
struct TPhPathProf { void* iPath; void* iCaller; TUint iTicks, iN; int iSegs, iTx, iTy; TUint iModes; };
static TPhPathProf gPathProf[32];
static TUint gPathProfCalls, gPathProfDropped;
void PhPathProf(void* aPath, int aSegs, int aTx, int aTy, unsigned aModes, unsigned aTicks, void* aCaller)
	{
	TPhPathProf* e = NULL;
	for (int i = 0; i < 32 && !e; i++)
		if (gPathProf[i].iN && gPathProf[i].iPath == aPath && gPathProf[i].iCaller == aCaller) e = &gPathProf[i];
	for (int i = 0; i < 32 && !e; i++)
		if (!gPathProf[i].iN) { e = &gPathProf[i]; e->iPath = aPath; e->iCaller = aCaller; }
	if (e) { e->iTicks += aTicks; ++e->iN; e->iSegs = aSegs; e->iTx = aTx; e->iTy = aTy; e->iModes = aModes; }
	else ++gPathProfDropped;
	if ((++gPathProfCalls & 255) != 0)
		return;
	static TInt freq;
	if (!freq) HAL::Get(HAL::EFastCounterFrequency, freq);
	RDebug::Printf("PH: alf: path prof: 256 drawPath calls, %u not tracked; top by time:", gPathProfDropped);
	for (int k = 0; k < 8; k++)
		{
		int best = -1;
		for (int i = 0; i < 32; i++)
			if (gPathProf[i].iN && (best < 0 || gPathProf[i].iTicks > gPathProf[best].iTicks)) best = i;
		if (best < 0) break;
		const TPhPathProf& b = gPathProf[best];
		RDebug::Printf("PH: alf: path prof: path %08x caller %08x n=%u %u us segs=%d at %d,%d modes=%u",
			(TUint)b.iPath, (TUint)b.iCaller, b.iN, (TUint)((TUint64)b.iTicks * 1000000 / freq), b.iSegs, b.iTx, b.iTy, b.iModes);
		gPathProf[best].iN = 0;
		}
	for (int i = 0; i < 32; i++) gPathProf[i].iN = 0;
	gPathProfDropped = 0;
	}
static TUint gBlitPix[2], gBlitTicks[2], gBlitMulPix;	// (timing builds) PhRiFastDrawImage CPU loops: pixels and ticks
static void PhTimeReport()
	{
	static TInt freq;
	if (!freq) HAL::Get(HAL::EFastCounterFrequency, freq);
	const TUint n = gTimeN[0] + gTimeN[1] + gTimeN[2];
	if ((n & 255) == 0 && n)
		RDebug::Printf("PH: alf: RI time inside the calls: drawImage %u ms (x%u), drawPath %u ms (x%u), vgClear %u ms (x%u)",
			(TUint)((TUint64)gTimeTicks[0] * 1000 / freq), gTimeN[0], (TUint)((TUint64)gTimeTicks[1] * 1000 / freq), gTimeN[1], (TUint)((TUint64)gTimeTicks[2] * 1000 / freq), gTimeN[2]);
	if ((n & 255) == 0 && n)
		RDebug::Printf("PH: alf: RI blit loops: fast %u px %u ms, general %u px %u ms (multiply %u px)",
			gBlitPix[0], (TUint)((TUint64)gBlitTicks[0] * 1000 / freq), gBlitPix[1], (TUint)((TUint64)gBlitTicks[1] * 1000 / freq), gBlitMulPix);
	}
static TUint gFmtN;
static void PhDeny(TInt aWhy) { ++gDeny[aWhy]; }
static void PhReport(TUint calls, TUint taken)
	{
	if ((calls & 63) == 0)
		RDebug::Printf("PH: alf: RI fastpath: drawImage calls %u taken %u; refused: mask/xform %u mode %u blend %u matrix %u fractional %u format %u overlap %u paint %u samples %u other %u",
			calls, taken, gDeny[0], gDeny[1], gDeny[2], gDeny[3], gDeny[4], gDeny[5], gDeny[6], gDeny[7], gDeny[8], gDeny[9]);
	}

static void PhImageToRgba(Image* img, TUint8* out)
	{
	const Color::Descriptor& sd = img->m_desc;
	const TInt w = img->m_width, h = img->m_height, bpp = sd.bitsPerPixel;
	const TUint rs = sd.redShift, gs = sd.greenShift, bs = sd.blueShift, as = sd.alphaShift, ls = sd.luminanceShift;
	const TUint rmax = sd.redBits ? (1u << sd.redBits) - 1 : 0, gmax = sd.greenBits ? (1u << sd.greenBits) - 1 : 0, bmax = sd.blueBits ? (1u << sd.blueBits) - 1 : 0;
	const TUint amax = sd.alphaBits ? (1u << sd.alphaBits) - 1 : 0, lmax = sd.luminanceBits ? (1u << sd.luminanceBits) - 1 : 0;
	const bool srcPre = sd.isPremultiplied();
	for (TInt y = 0; y < h; y++)
		{
		const RIuint8* row = img->m_data + (y + img->m_storageOffsetY) * img->m_stride;
		for (TInt x = 0; x < w; x++)
			{
			const TInt i = x + img->m_storageOffsetX;
			TUint sa, sr, sg, sb;
			if (bpp == 32)
				{
				const RIuint32 p = ((const RIuint32*)row)[i];
				sa = amax ? ((p >> as) & 255) : 255;
				sr = (p >> rs) & 255; sg = (p >> gs) & 255; sb = (p >> bs) & 255;
				}
			else
				{
				const TUint p = bpp == 16 ? ((const RIuint16*)row)[i] : row[i];
				if (lmax)
					{ sr = sg = sb = (((p >> ls) & lmax) * 255 + lmax / 2) / lmax; }
				else
					{
					sr = rmax ? (((p >> rs) & rmax) * 255 + rmax / 2) / rmax : 255;
					sg = gmax ? (((p >> gs) & gmax) * 255 + gmax / 2) / gmax : 255;
					sb = bmax ? (((p >> bs) & bmax) * 255 + bmax / 2) / bmax : 255;
					}
				sa = amax ? (((p >> as) & amax) * 255 + amax / 2) / amax : 255;
				}
			if (!srcPre && sa != 255)
				{
				sr = PhDiv255(sr * sa + 127);
				sg = PhDiv255(sg * sa + 127);
				sb = PhDiv255(sb * sa + 127);
				}
			TUint8* o = out + (y * w + x) * 4;
			o[0] = (TUint8)sr; o[1] = (TUint8)sg; o[2] = (TUint8)sb; o[3] = (TUint8)sa;
			}
		}
	}

// One row of a scaled image. Functions of their own: inlined into the drawing below they run out of registers.
struct TPhScaledRow
	{
	const RIuint32* r0;		// the two rows of the image
	const RIuint32* r1;
	TInt w, stepX;
	TUint wy, rs, gs, bs, as, drs, dgs, dbs, das, mr, mg, mb, ma;
	bool srcAlpha, over, multiply;
	};
// a pixel between four neighbours, two channels at a time: bytes 0 and 2, then 1 and 3
static inline RIuint32 PhBilinear(RIuint32 p00, RIuint32 p01, RIuint32 p10, RIuint32 p11, TUint wx, TUint wy)
	{
	const RIuint32 m = 0x00ff00ffu;
	const TUint ux = 256 - wx, uy = 256 - wy;
	const RIuint32 t0 = ((p00 & m) * ux + (p01 & m) * wx) >> 8 & m, t1 = ((p10 & m) * ux + (p11 & m) * wx) >> 8 & m;
	const RIuint32 u0 = ((p00 >> 8 & m) * ux + (p01 >> 8 & m) * wx) >> 8 & m, u1 = ((p10 >> 8 & m) * ux + (p11 >> 8 & m) * wx) >> 8 & m;
	return ((t0 * uy + t1 * wy) >> 8 & m) | ((u0 * uy + u1 * wy) >> 8 & m) << 8;
	}
// opaque beside fully transparent: such a border stays sharp
static inline bool PhSharpBorder(RIuint32 p00, RIuint32 p01, RIuint32 p10, RIuint32 p11, TUint as)
	{
	if (((p00 & p01 & p10 & p11) >> as & 255) == 255)
		return false;
	const TUint a00 = (p00 >> as) & 255, a01 = (p01 >> as) & 255, a10 = (p10 >> as) & 255, a11 = (p11 >> as) & 255;
	return (!a00 || !a01 || !a10 || !a11) && (a00 == 255 || a01 == 255 || a10 == 255 || a11 == 255);
	}
// all four channels times n / 255, rounded like PhDiv255(channel * n + 127)
static inline RIuint32 PhTimes(RIuint32 v, TUint n)
	{
	const RIuint32 m = 0x00ff00ffu;
	RIuint32 lo = (v & m) * n + 0x007f007fu, hi = (v >> 8 & m) * n + 0x007f007fu;
	lo = (lo + 0x00010001u + (lo >> 8 & m)) >> 8 & m;
	hi = (hi + 0x00010001u + (hi >> 8 & m)) & ~m;
	return lo | hi;
	}
// Image and surface have the same channel order and all channels are multiplied by the same number (an opacity). Most of a window is flat: four equal
// neighbours need no weights, and a value that was multiplied for the pixel before is taken again.
static void __attribute__((noinline)) PhScaledRowSame(const TPhScaledRow& k, RIuint32* drow, TInt x0, TInt x1, TInt fx)
	{
	const RIuint32* const r0 = k.r0;
	const RIuint32* const r1 = k.r1;
	const RIuint32 m = 0x00ff00ffu, solid = k.srcAlpha ? 0 : 255u << k.as;
	const TInt right = (k.w - 1) << 16, stepX = k.stepX;
	const TUint wy = k.wy, as = k.as, mul = k.ma;
	const bool over = k.over;
	TInt at = -1;
	RIuint32 p00 = 0, p01 = 0, p10 = 0, p11 = 0, last = 0, made = 0;
	bool flat = false, sharp = false, known = false;
	for (TInt x = x0; x < x1; x++, fx += stepX)
		{
		TInt cx = fx < 0 ? 0 : fx;
		if (cx > right) cx = right;
		if (cx >> 16 != at)
			{
			at = cx >> 16;
			const TInt i1 = cx < right ? at + 1 : at;
			p00 = r0[at]; p01 = r0[i1]; p10 = r1[at]; p11 = r1[i1];
			flat = !((p00 ^ p01) | (p00 ^ p10) | (p00 ^ p11));
			sharp = !flat && !solid && PhSharpBorder(p00, p01, p10, p11, as);
			}
		RIuint32 v = p00;
		if (!flat)
			{
			const TUint wx = (TUint)(cx >> 8) & 255;
			v = sharp ? (wy < 128 ? (wx < 128 ? p00 : p01) : (wx < 128 ? p10 : p11)) : PhBilinear(p00, p01, p10, p11, wx, wy);
			}
		if (v != last || !known)
			{
			last = v;
			known = true;
			made = mul == 255 ? v | solid : PhTimes(v | solid, mul);
			}
		const TUint sa = (made >> as) & 255;
		if (!over || sa == 255)
			drow[x] = made;
		else if (sa)
			{
			const RIuint32 b = PhTimes(drow[x], 255 - sa);
			RIuint32 lo = (made & m) + (b & m), hi = (made >> 8 & m) + (b >> 8 & m);
			lo |= (lo >> 8 & 0x00010001u) * 255;		// more than 255: 255
			hi |= (hi >> 8 & 0x00010001u) * 255;
			drow[x] = (lo & m) | (hi & m) << 8;
			}
		}
	}
static void __attribute__((noinline)) PhScaledRowAny(const TPhScaledRow& k, RIuint32* drow, TInt x0, TInt x1, TInt fx)
	{
	for (TInt x = x0; x < x1; x++, fx += k.stepX)
		{
		TInt cx = fx < 0 ? 0 : fx;
		if (cx > (k.w - 1) << 16) cx = (k.w - 1) << 16;
		const TInt i0 = cx >> 16, i1 = i0 + 1 < k.w ? i0 + 1 : i0;
		const TUint wx = (TUint)(cx >> 8) & 255;
		const RIuint32 p00 = k.r0[i0], p01 = k.r0[i1], p10 = k.r1[i0], p11 = k.r1[i1];
		const RIuint32 v = k.srcAlpha && PhSharpBorder(p00, p01, p10, p11, k.as) ? (k.wy < 128 ? (wx < 128 ? p00 : p01) : (wx < 128 ? p10 : p11)) :
			PhBilinear(p00, p01, p10, p11, wx, k.wy);
		TUint sr = (v >> k.rs) & 255, sg = (v >> k.gs) & 255, sb = (v >> k.bs) & 255, sa = k.srcAlpha ? (v >> k.as) & 255 : 255;
		if (k.multiply)
			{
			sr = PhDiv255(sr * k.mr + 127); sg = PhDiv255(sg * k.mg + 127); sb = PhDiv255(sb * k.mb + 127); sa = PhDiv255(sa * k.ma + 127);
			}
		RIuint32& q = drow[x];
		if (!k.over || sa == 255)
			q = (sr << k.drs) | (sg << k.dgs) | (sb << k.dbs) | (sa << k.das);
		else if (sa != 0)
			{
			const TUint ia = 255 - sa;
			TUint orr = sr + PhDiv255(((q >> k.drs) & 255) * ia + 127), og = sg + PhDiv255(((q >> k.dgs) & 255) * ia + 127);
			TUint ob = sb + PhDiv255(((q >> k.dbs) & 255) * ia + 127), oa = sa + PhDiv255(((q >> k.das) & 255) * ia + 127);
			if (orr > 255) orr = 255;
			if (og > 255) og = 255;
			if (ob > 255) ob = 255;
			if (oa > 255) oa = 255;
			q = (orr << k.drs) | (og << k.dgs) | (ob << k.dbs) | (oa << k.das);
			}
		}
	}
static void PhScaledRow(const TPhScaledRow& k, RIuint32* drow, TInt x0, TInt x1, TInt fx)
	{
	if (k.rs == k.drs && k.gs == k.dgs && k.bs == k.dbs && k.as == k.das && (!k.multiply || (k.mr == k.ma && k.mg == k.ma && k.mb == k.ma)))
		PhScaledRowSame(k, drow, x0, x1, fx);
	else
		PhScaledRowAny(k, drow, x0, x1, fx);
	}

// An axis-aligned scale of a 32-bit 8:8:8(:8) image, bilinear, mirrored or not: transition effects scale whole layers every frame, and the windows of an
// enlarged group are drawn at the group's scale. OpenVG's images start at the bottom, so a window's image comes with a negative vertical scale. An image
// takes the pixels whose centres are inside it: pieces that share an edge meet without a gap. The reference pixel pipe is far slower and smooths the
// edges, so what is behind two pieces would show through where they meet. For the same reason a border between opaque and fully transparent pixels
// inside an image stays sharp: beside a window's part of an image nothing is drawn, and a mixture with that would be half transparent.
static TUint gScaledTaken;
static bool PhRiScaledDraw(VGContext* c, Surface* s, Image* img, RIfloat a, RIfloat dd, RIfloat tx, RIfloat ty, bool multiply, Paint* paint)
	{
	Image* dst = s->m_image;
	if (!dst || !dst->m_data || !img->m_data || PhAbs(a) < 1e-3f || PhAbs(dd) < 1e-3f)
		return false;
	const Color::Descriptor& sd = img->m_desc;
	const Color::Descriptor& dsd = dst->m_desc;
	if (dsd.bitsPerPixel != 32 || dsd.redBits != 8 || dsd.greenBits != 8 || dsd.blueBits != 8 || dsd.alphaBits != 8 || !dsd.isPremultiplied() || dsd.isLuminance() ||
		sd.bitsPerPixel != 32 || sd.redBits != 8 || sd.greenBits != 8 || sd.blueBits != 8 || sd.isLuminance() ||
		(sd.alphaBits && (sd.alphaBits != 8 || !sd.isPremultiplied())) || sd.isNonlinear() != dsd.isNonlinear())
		return false;
	const int sw = s->getWidth(), sh = s->getHeight();
	Rectangle clips[KMaxClips];
	int nclip = 0;
	if (c->m_scissoring)
		{
		const int n = c->m_scissor.size();
		if (n > KMaxClips)
			return false;
		for (int i = 0; i < n; i++)
			if (c->m_scissor[i].width > 0 && c->m_scissor[i].height > 0)
				clips[nclip++] = c->m_scissor[i];
		}
	else
		{
		clips[0].x = 0; clips[0].y = 0; clips[0].width = sw; clips[0].height = sh;
		nclip = 1;
		}
	const TInt w = img->m_width, h = img->m_height;
	if (w <= 0 || h <= 0)
		return true;
	// the pixels whose centres fall inside the transformed image
	const TInt xe0 = PhCeil(tx - 0.5f), xe1 = PhCeil(tx + w * a - 0.5f);
	const TInt ye0 = PhCeil(ty - 0.5f), ye1 = PhCeil(ty + h * dd - 0.5f);
	const TInt xa0 = a > 0 ? xe0 : xe1, xb0 = a > 0 ? xe1 : xe0;
	const TInt ya0 = dd > 0 ? ye0 : ye1, yb0 = dd > 0 ? ye1 : ye0;
	Rectangle bnd; bnd.x = 0; bnd.y = 0; bnd.width = sw; bnd.height = sh;
	Rectangle dr; dr.x = xa0; dr.y = ya0; dr.width = xb0 - xa0; dr.height = yb0 - ya0;
	bnd.intersect(dr);
	if (bnd.width <= 0 || bnd.height <= 0)
		return true;
	if (PhvgSurfaceGpu(s))
		{
		int rects[64][4];
		const int nr = PhBandRects(clips, nclip, bnd, rects, 64);
		if (nr == 0)
			return true;
		if (nr > 0)
			{
			float mul[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
			if (multiply)
				{
				Color pc = paint->m_paintColor;
				pc.clamp();
				pc.convert(Color::sRGBA_PRE);
				mul[0] = pc.r; mul[1] = pc.g; mul[2] = pc.b; mul[3] = pc.a;
				}
			const float M[6] = { a, 0.0f, tx, 0.0f, dd, ty };
			if (PhvgImageResident(img) && PhvgDrawResident(s, img, M, c->m_blendMode == VG_BLEND_SRC, mul, &rects[0][0], nr))
				{
				++gGpuImg;
				return true;
				}
			PhvgImageCpuAccess(img, false);
			const TUint hash = PhImageHash(img, w, h);
			const int blendSrc = c->m_blendMode == VG_BLEND_SRC;
			int r = PhvgDrawImage(s, img, w, h, hash, M, blendSrc, mul, &rects[0][0], nr, NULL);
			if (r == -2)
				{
				TUint8* buf = (TUint8*)PhScratchAlloc(w * h * 4);
				r = 0;
				if (buf)
					{
					PhImageToRgba(img, buf);
					r = PhvgDrawImage(s, img, w, h, hash, M, blendSrc, mul, &rects[0][0], nr, buf);
					PhScratchFree(buf);
					}
				}
			if (r == 1)
				{
				++gGpuImg;
				return true;
				}
			}
		++gGpuImgDecl;
		}
	PhvgImageCpuAccess(img, false);
	PhvgCpuAccess(s, true);
	TUint mr = 255, mg = 255, mb = 255, ma = 255;
	if (multiply)
		{
		Color pc = paint->m_paintColor;
		pc.convert(Color::sRGBA_PRE);
		mr = (TUint)(pc.r * 255.0f + 0.5f); mg = (TUint)(pc.g * 255.0f + 0.5f); mb = (TUint)(pc.b * 255.0f + 0.5f); ma = (TUint)(pc.a * 255.0f + 0.5f);
		if (mr > 255) mr = 255;
		if (mg > 255) mg = 255;
		if (mb > 255) mb = 255;
		if (ma > 255) ma = 255;
		}
	const bool srcAlpha = sd.alphaBits > 0, over = c->m_blendMode == VG_BLEND_SRC_OVER;
	const TUint rs = sd.redShift, gs = sd.greenShift, bs = sd.blueShift, as = sd.alphaShift;
	const TUint drs = dsd.redShift, dgs = dsd.greenShift, dbs = dsd.blueShift, das = dsd.alphaShift;
	const TInt dstOffX = dst->m_storageOffsetX, dstOffY = dst->m_storageOffsetY;
	const TInt srcOffX = img->m_storageOffsetX, srcOffY = img->m_storageOffsetY;
	// source coordinates in 16.16 fixed point
	TPhScaledRow k;
	k.stepX = (TInt)(65536.0f / a);
	k.w = w; k.srcAlpha = srcAlpha; k.over = over; k.multiply = multiply;
	k.rs = rs; k.gs = gs; k.bs = bs; k.as = as; k.drs = drs; k.dgs = dgs; k.dbs = dbs; k.das = das;
	k.mr = mr; k.mg = mg; k.mb = mb; k.ma = ma;
	int sp[KMaxClips][2];
	for (TInt y = bnd.y; y < bnd.y + bnd.height; y++)
		{
		const int ns = PhRowSpans(clips, nclip, y, bnd.x, bnd.x + bnd.width, sp);
		if (!ns)
			continue;
		TInt fy = (TInt)((((RIfloat)y + 0.5f - ty) / dd - 0.5f) * 65536.0f);
		if (fy < 0) fy = 0;
		if (fy > (h - 1) << 16) fy = (h - 1) << 16;
		const TInt j0 = fy >> 16, j1 = j0 + 1 < h ? j0 + 1 : j0;
		const TUint wy = (TUint)(fy >> 8) & 255;
		const RIuint32* r0 = (const RIuint32*)(img->m_data + (j0 + srcOffY) * img->m_stride) + srcOffX;
		const RIuint32* r1 = (const RIuint32*)(img->m_data + (j1 + srcOffY) * img->m_stride) + srcOffX;
		RIuint32* drow = (RIuint32*)(dst->m_data + (y + dstOffY) * dst->m_stride) + dstOffX;
		k.r0 = r0; k.r1 = r1; k.wy = wy;
		for (int si = 0; si < ns; si++)
			{
			const TInt fx = (TInt)((((RIfloat)sp[si][0] + 0.5f - tx) / a - 0.5f) * 65536.0f);
			PhScaledRow(k, drow, sp[si][0], sp[si][1], fx);
			}
		}
	if (++gScaledTaken == 1 || (gScaledTaken & 255) == 0)
		RDebug::Printf("PH: alf: RI scaled vgDrawImage: taken %u (last %dx%d scale %d/1000 x %d/1000)", gScaledTaken, w, h, (int)(a * 1000), (int)(dd * 1000));
	return true;
	}

// (2026-11-13) a quarter turn at whole pixels (the landscape UI on the portrait panel: ALF draws each window's layer
// rotated by 90 or 270 degrees every frame). The reference pixel pipe resampled it per pixel (Color::unpack, convert
// with gamma/invgamma, pack: ~80% of alfredserver in landscape). Here a nearest-pixel copy, which is what the reference
// gives at whole-pixel positions (pixel centres map onto pixel centres): 32-bit 8:8:8(:8) premultiplied or opaque, or
// opaque 5:6:5 sources, into the 32-bit premultiplied surface of the same linearity; VG_BLEND_SRC or SRC_OVER, no tint.
static TUint gRotTaken;
static bool PhRiRotatedDraw(VGContext* c, Surface* s, Image* img, RIfloat b, RIfloat cc, RIfloat tx, RIfloat ty)
	{
	Image* dst = s->m_image;
	if (!dst || !dst->m_data || !img->m_data)
		return false;
	const TInt itx = PhRound(tx), ity = PhRound(ty);
	if (PhAbs(tx - (RIfloat)itx) > 1e-3f || PhAbs(ty - (RIfloat)ity) > 1e-3f)
		return false;
	const Color::Descriptor& sd = img->m_desc;
	const Color::Descriptor& dsd = dst->m_desc;
	if (dsd.bitsPerPixel != 32 || dsd.redBits != 8 || dsd.greenBits != 8 || dsd.blueBits != 8 || dsd.alphaBits != 8 || !dsd.isPremultiplied() || dsd.isLuminance() ||
		sd.isLuminance() || sd.isNonlinear() != dsd.isNonlinear())
		return false;
	const bool is32 = sd.bitsPerPixel == 32 && sd.redBits == 8 && sd.greenBits == 8 && sd.blueBits == 8 && (!sd.alphaBits || (sd.alphaBits == 8 && sd.isPremultiplied()));
	const bool is565 = sd.bitsPerPixel == 16 && sd.redBits == 5 && sd.greenBits == 6 && sd.blueBits == 5 && !sd.alphaBits;
	if (!is32 && !is565)
		return false;
	// image pixel (u,v) -> surface pixel (x,y): x = b*v + tx, y = cc*u + ty (pixel squares: a negative axis is one off)
	const TInt w = img->m_width, h = img->m_height;
	const TInt x0 = b > 0 ? itx : itx - h, y0 = cc > 0 ? ity : ity - w;
	Rectangle clips[KMaxClips];
	int nclip = 0;
	const int sw = s->getWidth(), sh = s->getHeight();
	if (c->m_scissoring)
		{
		const int n = c->m_scissor.size();
		if (n > KMaxClips)
			return false;
		for (int i = 0; i < n; i++)
			if (c->m_scissor[i].width > 0 && c->m_scissor[i].height > 0)
				clips[nclip++] = c->m_scissor[i];
		}
	else
		{
		clips[0].x = 0; clips[0].y = 0; clips[0].width = sw; clips[0].height = sh;
		nclip = 1;
		}
	Rectangle bnd; bnd.x = 0; bnd.y = 0; bnd.width = sw; bnd.height = sh;
	Rectangle dr; dr.x = x0; dr.y = y0; dr.width = h; dr.height = w;
	bnd.intersect(dr);
	if (bnd.width <= 0 || bnd.height <= 0)
		return true;
	if (PhvgSurfaceGpu(s))
		{	// the GPU image draw takes any affine matrix: the same quarter turn as one textured quad
		int rects[64][4];
		const int nr = PhBandRects(clips, nclip, bnd, rects, 64);
		if (nr == 0)
			return true;
		if (nr < 0)
			return false;
		const float M[6] = { 0.0f, (float)b, (float)itx, (float)cc, 0.0f, (float)ity };
		const float mul[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		const int blendSrc = c->m_blendMode == VG_BLEND_SRC;
		if (PhvgImageResident(img) && PhvgDrawResident(s, img, M, blendSrc, mul, &rects[0][0], nr))
			return true;
		PhvgImageCpuAccess(img, false);
		const TUint hash = PhImageHash(img, w, h);
		int r = PhvgDrawImage(s, img, w, h, hash, M, blendSrc, mul, &rects[0][0], nr, NULL);
		if (r == -2)
			{
			TUint8* buf = (TUint8*)PhScratchAlloc(w * h * 4);
			r = 0;
			if (buf)
				{
				PhImageToRgba(img, buf);
				r = PhvgDrawImage(s, img, w, h, hash, M, blendSrc, mul, &rects[0][0], nr, buf);
				PhScratchFree(buf);
				}
			}
		if (r == 1)
			{
			if ((++gRotTaken & 255) == 1)
				RDebug::Printf("PH: alf: RI rotated drawImage (GPU): taken %u (last %dx%d bpp %d)", gRotTaken, w, h, sd.bitsPerPixel);
			return true;
			}
		}
	PhvgImageCpuAccess(img, false);
	PhvgCpuAccess(s, true);
	const bool over = c->m_blendMode == VG_BLEND_SRC_OVER && sd.alphaBits;
	const TUint rs = sd.redShift, gs = sd.greenShift, bs = sd.blueShift, as = sd.alphaShift;
	const TUint drs = dsd.redShift, dgs = dsd.greenShift, dbs = dsd.blueShift, das = dsd.alphaShift;
	const RIuint32 amask = 255u << das;
	const TInt sstride = img->m_stride;
	const RIuint8* sbase = img->m_data + img->m_storageOffsetY * sstride;
	const TInt bpp = sd.bitsPerPixel / 8;
	int sp[KMaxClips][2];
	for (TInt y = bnd.y; y < bnd.y + bnd.height; y++)
		{
		const TInt u = cc > 0 ? y - ity : ity - y - 1;		// the image column this surface row reads
		const int ns = PhRowSpans(clips, nclip, y, bnd.x, bnd.x + bnd.width, sp);
		RIuint32* drow = (RIuint32*)(dst->m_data + (y + dst->m_storageOffsetY) * dst->m_stride) + dst->m_storageOffsetX;
		const RIuint8* scol = sbase + (u + img->m_storageOffsetX) * bpp;
		for (int si = 0; si < ns; si++)
			for (TInt x = sp[si][0]; x < sp[si][1]; x++)
				{
				const TInt v = b > 0 ? x - itx : itx - x - 1;	// the image row
				const RIuint8* p = scol + v * sstride;
				RIuint32 d, sa = 255;
				if (is32)
					{
					const RIuint32 q = *(const RIuint32*)p;
					if (sd.alphaBits) sa = (q >> as) & 255;
					d = (((q >> rs) & 255) << drs) | (((q >> gs) & 255) << dgs) | (((q >> bs) & 255) << dbs) | (sa << das);
					}
				else
					{
					const RIuint32 q = *(const RIuint16*)p;
					const RIuint32 r5 = (q >> rs) & 31, g6 = (q >> gs) & 63, b5 = (q >> bs) & 31;
					d = (((r5 << 3) | (r5 >> 2)) << drs) | (((g6 << 2) | (g6 >> 4)) << dgs) | (((b5 << 3) | (b5 >> 2)) << dbs) | amask;
					}
				if (!over || sa == 255)
					drow[x] = d;
				else if (sa != 0)
					{
					const RIuint32 ia = 255 - sa, o = drow[x];
					RIuint32 rb = (o & 0x00ff00ffu) * ia, ag = ((o >> 8) & 0x00ff00ffu) * ia;
					rb = ((rb + 0x00800080u + ((rb >> 8) & 0x00ff00ffu)) >> 8) & 0x00ff00ffu;	// /255, rounded
					ag = ((ag + 0x00800080u + ((ag >> 8) & 0x00ff00ffu)) >> 8) & 0x00ff00ffu;
					drow[x] = d + (rb | (ag << 8));
					}
				}
		}
	if ((++gRotTaken & 255) == 1)
		RDebug::Printf("PH: alf: RI rotated drawImage: taken %u (last %dx%d bpp %d)", gRotTaken, w, h, sd.bitsPerPixel);
	return true;
	}

// One row of 32-bit premultiplied pixels over the destination, both in the same channel order. A page of a program is mostly
// clear or solid: four pixels at a time are skipped or copied when they all are, and only the rest is blended one by one.
static void PhOverRow(RIuint32* d, const RIuint32* s, TInt n, TUint das)
	{
	const RIuint32 am = 255u << das;
	const RIuint32* const end = s + n;
	while (s < end)
		{
		while (end - s >= 4)
			{
			const RIuint32 a = s[0], b = s[1], c = s[2], e = s[3];
			if (((a | b | c | e) & am) == 0)
				;
			else if ((a & b & c & e & am) == am)
				{
				d[0] = a; d[1] = b; d[2] = c; d[3] = e;
				}
			else
				break;
			s += 4;
			d += 4;
			}
		for (TInt k = end - s < 4 ? (TInt)(end - s) : 4; k > 0; k--, s++, d++)
			{
			const RIuint32 v = *s;
			const RIuint32 sa = (v >> das) & 255;
			if (sa == 255)
				*d = v;
			else if (sa != 0)
				{
				const RIuint32 ia = 255 - sa, q = *d;
				RIuint32 rb = (q & 0x00ff00ffu) * ia, ag = ((q >> 8) & 0x00ff00ffu) * ia;
				rb = ((rb + 0x00800080u + ((rb >> 8) & 0x00ff00ffu)) >> 8) & 0x00ff00ffu;	// /255, rounded
				ag = ((ag + 0x00800080u + ((ag >> 8) & 0x00ff00ffu)) >> 8) & 0x00ff00ffu;
				*d = v + (rb | (ag << 8));
				}
			}
		}
	}

static bool PhRiFastDrawImageImpl(VGContext* c, Image* img, const Matrix3x3& m)
	{
	static TUint calls, taken, denied;
	++calls;
	PhReport(calls, taken);
	PhTimeReport();
	Drawable* d = c->getCurrentDrawable();
	if (!d)
		return false;
	Surface* s = d->getColorBuffer();
	if (!s || s->getNumSamples() != 1)
		{ PhDeny(8); return false; }
	bool ok = true;
	if (c->m_masking || c->m_colorTransform)
		{ PhDeny(0); ok = false; }
	// VG_DRAW_IMAGE_MULTIPLY with a solid colour paint = the image times the paint colour (Hitchcock's opacity / tint)
	Paint* paint = (Paint*)PHE_WSP(c->m_fillPaint);
	bool multiply = false;
	if (ok && c->m_imageMode == VG_DRAW_IMAGE_MULTIPLY)
		{
		if (!paint || paint->m_paintType != VG_PAINT_TYPE_COLOR)
			{ PhDeny(7); ok = false; }
		multiply = true;
		}
	else if (ok && c->m_imageMode != VG_DRAW_IMAGE_NORMAL)
		{ PhDeny(1); ok = false; }
	if (ok && c->m_blendMode != VG_BLEND_SRC && c->m_blendMode != VG_BLEND_SRC_OVER)
		{ PhDeny(2); ok = false; }
	if (!ok || !m.isAffine())
		{
		++denied;
		return false;
		}
	const RIfloat a = m[0].x, b = m[0].y, tx = m[0].z, cc = m[1].x, dd = m[1].y, ty = m[1].z;
	if (PhAbs(b) > 1e-3f || PhAbs(cc) > 1e-3f || PhAbs(PhAbs(a) - 1.0f) > 1e-3f || PhAbs(PhAbs(dd) - 1.0f) > 1e-3f)
		{
		if (PhAbs(b) <= 1e-3f && PhAbs(cc) <= 1e-3f && PhRiScaledDraw(c, s, img, a, dd, tx, ty, multiply, paint))
			{
			++taken;
			return true;
			}
		if (PhAbs(a) <= 1e-3f && PhAbs(dd) <= 1e-3f && PhAbs(PhAbs(b) - 1.0f) <= 1e-3f && PhAbs(PhAbs(cc) - 1.0f) <= 1e-3f &&
			!multiply && PhRiRotatedDraw(c, s, img, b, cc, tx, ty))
			{
			++taken;
			return true;
			}
		PhDeny(3);
		++denied;
		return false;
		}
	const TInt itx = PhRound(tx), ity = PhRound(ty);
	if (PhAbs(tx - (RIfloat)itx) > 1e-3f || PhAbs(ty - (RIfloat)ity) > 1e-3f)
		{
		// a fractional position (an effect's last frames): the bilinear path samples it like the reference pipe
		if (PhRiScaledDraw(c, s, img, a, dd, tx, ty, multiply, paint))
			{
			++taken;
			return true;
			}
		PhDeny(4);
		++denied;
		return false;
		}
	const bool flipX = a < 0, flipY = dd < 0;
	Image* dst = s->m_image;
	if (!dst || !dst->m_data || !img->m_data)
		return false;
	const Color::Descriptor& sd = img->m_desc;
	const Color::Descriptor& dsd = dst->m_desc;
	const bool srcColour = sd.redBits + sd.greenBits + sd.blueBits + sd.luminanceBits > 0;
	if (dsd.bitsPerPixel != 32 || dsd.redBits != 8 || dsd.greenBits != 8 || dsd.blueBits != 8 || dsd.alphaBits != 8 || !dsd.isPremultiplied() || dsd.isLuminance() ||
		(sd.bitsPerPixel != 8 && sd.bitsPerPixel != 16 && sd.bitsPerPixel != 32) || (srcColour && sd.isNonlinear() != dsd.isNonlinear()))
		{
		if (gFmtN < 12)
			{
			gFmtN++;
			RDebug::Printf("PH: alf: RI fast vgDrawImage refused format: src fmt %x bpp %d rgbl %d%d%d%d a %d, dst fmt %x bpp %d", (unsigned)sd.internalFormat, sd.bitsPerPixel, sd.redBits, sd.greenBits, sd.blueBits, sd.luminanceBits, sd.alphaBits, (unsigned)dsd.internalFormat, dsd.bitsPerPixel);
			}
		PhDeny(5);
		++denied;
		return false;
		}
	const bool srcAlpha = sd.alphaBits > 0, srcPre = sd.isPremultiplied();
	// destination rectangle (surface space) of the transformed image
	const TInt w = img->m_width, h = img->m_height;
	const TInt x0 = flipX ? itx - w : itx, x1 = x0 + w;
	const TInt y0 = flipY ? ity - h : ity, y1 = y0 + h;
	// clip rectangles: the surface, or the union of the scissor rectangles
	Rectangle clips[KMaxClips];
	int nclip = 0;
	const int sw = s->getWidth(), sh = s->getHeight();
	if (c->m_scissoring)
		{
		const int n = c->m_scissor.size();
		if (n > KMaxClips)
			{ PhDeny(6); return false; }
		for (int i = 0; i < n; i++)
			if (c->m_scissor[i].width > 0 && c->m_scissor[i].height > 0)
				clips[nclip++] = c->m_scissor[i];
		}
	else
		{
		clips[0].x = 0; clips[0].y = 0; clips[0].width = sw; clips[0].height = sh;
		nclip = 1;
		}
	if (PhvgSurfaceGpu(s))
		{
		Rectangle bnd; bnd.x = 0; bnd.y = 0; bnd.width = sw; bnd.height = sh;
		Rectangle fp; fp.x = x0; fp.y = y0; fp.width = w; fp.height = h;
		bnd.intersect(fp);
		if (bnd.width <= 0 || bnd.height <= 0)
			return true;
		int rects[64][4];
		const int nr = PhBandRects(clips, nclip, bnd, rects, 64);
		if (nr == 0)
			return true;
		if (nr > 0)
			{
			TUint mr = 255, mg = 255, mb = 255, ma = 255;
			if (multiply)
				{
				Color pc = paint->m_paintColor;
				pc.convert(Color::sRGBA_PRE);
				mr = (TUint)(pc.r * 255.0f + 0.5f); mg = (TUint)(pc.g * 255.0f + 0.5f); mb = (TUint)(pc.b * 255.0f + 0.5f); ma = (TUint)(pc.a * 255.0f + 0.5f);
				if (mr > 255) mr = 255;
				if (mg > 255) mg = 255;
				if (mb > 255) mb = 255;
				if (ma > 255) ma = 255;
				}
			const float M[6] = { flipX ? -1.0f : 1.0f, 0.0f, (float)itx, 0.0f, flipY ? -1.0f : 1.0f, (float)ity };
			const float mul[4] = { multiply ? mr / 255.0f : 1.0f, multiply ? mg / 255.0f : 1.0f, multiply ? mb / 255.0f : 1.0f, multiply ? ma / 255.0f : 1.0f };
			if (PhvgImageResident(img) && PhvgDrawResident(s, img, M, c->m_blendMode == VG_BLEND_SRC, mul, &rects[0][0], nr))
				{
				++taken; ++gGpuImg;
				PhGpuReport();
				return true;
				}
			PhvgImageCpuAccess(img, false);
			const TUint th0 = PH_FB_NOW();
			const TUint hash = PhImageHash(img, w, h);
			gHashTicks += PH_FB_NOW() - th0;
			const int blendSrc = c->m_blendMode == VG_BLEND_SRC;
			int r = PhvgDrawImage(s, img, w, h, hash, M, blendSrc, mul, &rects[0][0], nr, NULL);
			if (r == -2)
				{
				TUint8* buf = (TUint8*)PhScratchAlloc(w * h * 4);
				if (buf)
					{
					const TUint tc0 = PH_FB_NOW();
					PhImageToRgba(img, buf);
					gConvTicks += PH_FB_NOW() - tc0;
					r = PhvgDrawImage(s, img, w, h, hash, M, blendSrc, mul, &rects[0][0], nr, buf);
					PhScratchFree(buf);
					}
				else
					r = 0;
				}
			if (r == 1)
				{
				++taken; ++gGpuImg;
				PhGpuReport();
				return true;
				}
			}
		++gGpuImgDecl;
		PhGpuReport();
		}
	PhvgImageCpuAccess(img, false);
	PhvgCpuAccess(s, true);
	const TInt dstOffX = dst->m_storageOffsetX, dstOffY = dst->m_storageOffsetY;
	const TInt srcOffX = img->m_storageOffsetX, srcOffY = img->m_storageOffsetY;
	const TUint rs = sd.redShift, gs = sd.greenShift, bs = sd.blueShift, as = sd.alphaShift;
	const TUint drs = dsd.redShift, dgs = dsd.greenShift, dbs = dsd.blueShift, das = dsd.alphaShift;
	const bool over = c->m_blendMode == VG_BLEND_SRC_OVER;
	TUint mr = 255, mg = 255, mb = 255, ma = 255;
	if (multiply)
		{
		Color pc = paint->m_paintColor;
		pc.convert(Color::sRGBA_PRE);
		mr = (TUint)(pc.r * 255.0f + 0.5f); mg = (TUint)(pc.g * 255.0f + 0.5f); mb = (TUint)(pc.b * 255.0f + 0.5f); ma = (TUint)(pc.a * 255.0f + 0.5f);
		if (mr > 255) mr = 255;
		if (mg > 255) mg = 255;
		if (mb > 255) mb = 255;
		if (ma > 255) ma = 255;
		}
	{
	Rectangle bnd; bnd.x = 0; bnd.y = 0; bnd.width = sw; bnd.height = sh;
	Rectangle dr; dr.x = x0; dr.y = y0; dr.width = w; dr.height = h;
	bnd.intersect(dr);
	const TInt bpp = sd.bitsPerPixel;
	const TUint rmax = sd.redBits ? (1u << sd.redBits) - 1 : 0, gmax = sd.greenBits ? (1u << sd.greenBits) - 1 : 0, bmax = sd.blueBits ? (1u << sd.blueBits) - 1 : 0;
	const TUint amax = sd.alphaBits ? (1u << sd.alphaBits) - 1 : 0, lmax = sd.luminanceBits ? (1u << sd.luminanceBits) - 1 : 0;
	const TUint ls = sd.luminanceShift;
	// (perf 2026-10-26) a 16/8-bit source channel scaled to 8 bits by a table built once per call: the per-pixel
	// "/ max" were library divisions (no hardware divide in the v5TE build)
	TUint8 eR[256], eG[256], eB[256], eA[256], eL[256];
	if (bpp != 32)
		{
		// a channel the format does not have (max 0: the alpha and luminance of 5:6:5) gets the one entry 0 without a
		// division: "/ 0" is a silent 0 on ARM but a divide exception on x86 (the window server's thread: a system crash)
		eR[0] = eG[0] = eB[0] = eA[0] = eL[0] = 0;
		for (TUint v = 0; rmax && v <= rmax; v++) eR[v] = (TUint8)((v * 255 + rmax / 2) / rmax);
		for (TUint v = 0; gmax && v <= gmax; v++) eG[v] = (TUint8)((v * 255 + gmax / 2) / gmax);
		for (TUint v = 0; bmax && v <= bmax; v++) eB[v] = (TUint8)((v * 255 + bmax / 2) / bmax);
		for (TUint v = 0; amax && v <= amax; v++) eA[v] = (TUint8)((v * 255 + amax / 2) / amax);
		for (TUint v = 0; lmax && v <= lmax; v++) eL[v] = (TUint8)((v * 255 + lmax / 2) / lmax);
		}
	int sp[KMaxClips][2];
	// (perf 2026-10-26) the common case -- a 32-bit premultiplied (or opaque) source in the destination's channel order,
	// not mirrored, no tint: a row copy where the result is the source, else two channels at a time in one multiply
	const bool same32 = bpp == 32 && !multiply && !flipX && rs == drs && gs == dgs && bs == dbs &&
		(srcAlpha ? (srcPre && as == das) : true);
#ifdef PH_RI_TIMING
	const TUint phB0 = PH_FB_NOW();
	if (!same32 && bnd.width * bnd.height >= 4096)
		{	// which big images miss the same-format loop (first 12 distinct)
		static TUint seen[12]; static int nseen;
		const TUint key = (TUint)sd.internalFormat << 24 ^ (TUint)bpp << 16 ^ rs << 12 ^ gs << 8 ^ bs << 4 ^ as ^ (multiply ? 1u << 31 : 0) ^ (flipX ? 1u << 30 : 0) ^ (srcPre ? 1u << 29 : 0);
		int k = 0;
		while (k < nseen && seen[k] != key) k++;
		if (k == nseen && nseen < 12)
			{
			seen[nseen++] = key;
			RDebug::Printf("PH: alf: RI blit general: %dx%d src fmt %x bpp %d shifts r%u g%u b%u a%u alpha %d pre %d, dst fmt %x shifts r%u g%u b%u a%u, flipX %d multiply %d",
				w, h, (unsigned)sd.internalFormat, bpp, rs, gs, bs, as, (int)srcAlpha, (int)srcPre, (unsigned)dsd.internalFormat, drs, dgs, dbs, das, (int)flipX, (int)multiply);
			}
		}
#endif
	if (same32)
		{
		const RIuint32 amask = 255u << das;
		for (TInt y = bnd.y; y < bnd.y + bnd.height; y++)
			{
			const int ns = PhRowSpans(clips, nclip, y, bnd.x, bnd.x + bnd.width, sp);
			const TInt j = flipY ? ity - y - 1 : y - ity;
			const RIuint32* srow = (const RIuint32*)(img->m_data + (j + srcOffY) * img->m_stride) + srcOffX - itx;
			RIuint32* drow = (RIuint32*)(dst->m_data + (y + dstOffY) * dst->m_stride) + dstOffX;
			for (int si = 0; si < ns; si++)
				{
				const TInt xa = sp[si][0], xb = sp[si][1];
				if (!srcAlpha)
					{
					for (TInt x = xa; x < xb; x++)
						drow[x] = srow[x] | amask;
					}
				else if (!over)
					Mem::Copy(drow + xa, srow + xa, (xb - xa) * 4);
				else
					PhOverRow(drow + xa, srow + xa, xb - xa, das);
				}
			}
		}
	// (perf 2026-10-26) 32-bit 8:8:8:8 source in another channel order (ARGB into RGBA: full-screen layers every frame):
	// the channels moved into place, then the same packed blend as above
	else if (bpp == 32 && !multiply && !flipX && dsd.alphaBits == 8 && sd.redBits == 8 && sd.greenBits == 8 && sd.blueBits == 8 &&
		(srcAlpha ? (srcPre && sd.alphaBits == 8) : true))
		{
		const RIuint32 amask = 255u << das;
		// (perf 2026-10-27) every channel moved by the same amount (ARGB -> RGBA: 8 bits up) = one word rotate; without source
		// alpha the byte rotated into the alpha slot is overwritten by amask below
		const int rot = (int)((drs - rs) & 31), lrot = (32 - rot) & 31;
		const bool isRot = rot != 0 && ((dgs - gs) & 31) == (TUint)rot && ((dbs - bs) & 31) == (TUint)rot && (!srcAlpha || ((das - as) & 31) == (TUint)rot);
		for (TInt y = bnd.y; y < bnd.y + bnd.height; y++)
			{
			const int ns = PhRowSpans(clips, nclip, y, bnd.x, bnd.x + bnd.width, sp);
			const TInt j = flipY ? ity - y - 1 : y - ity;
			const RIuint32* srow = (const RIuint32*)(img->m_data + (j + srcOffY) * img->m_stride) + srcOffX - itx;
			RIuint32* drow = (RIuint32*)(dst->m_data + (y + dstOffY) * dst->m_stride) + dstOffX;
			for (int si = 0; si < ns; si++)
				for (TInt x = sp[si][0]; x < sp[si][1]; x++)
					{
					const RIuint32 v = srow[x];
					const RIuint32 sa = srcAlpha ? (v >> as) & 255 : 255;
					const RIuint32 s = isRot ? (srcAlpha ? (v << rot) | (v >> lrot) : ((v << rot) | (v >> lrot)) & ~amask)
						: (((v >> rs) & 255) << drs) | (((v >> gs) & 255) << dgs) | (((v >> bs) & 255) << dbs) | (sa << das);
					if (sa == 255 || !over)
						drow[x] = s | (srcAlpha ? 0 : amask);
					else if (sa != 0)
						{
						const RIuint32 ia = 255 - sa, d = drow[x];
						RIuint32 rb = (d & 0x00ff00ffu) * ia, ag = ((d >> 8) & 0x00ff00ffu) * ia;
						rb = ((rb + 0x00800080u + ((rb >> 8) & 0x00ff00ffu)) >> 8) & 0x00ff00ffu;	// /255, rounded
						ag = ((ag + 0x00800080u + ((ag >> 8) & 0x00ff00ffu)) >> 8) & 0x00ff00ffu;
						drow[x] = s + (rb | (ag << 8));
						}
					}
			}
		}
	// (perf 2026-10-26) opaque 16-bit 5:6:5 (full-screen layers): three tables of destination words, already shifted
	else if (bpp == 16 && !multiply && !flipX && !srcAlpha && !lmax && dsd.alphaBits == 8 && sd.redBits == 5 && sd.greenBits == 6 && sd.blueBits == 5)
		{
		RIuint32 tR[32], tG[64], tB[32];
		for (TUint v = 0; v < 32; v++) { tR[v] = ((RIuint32)eR[v] << drs) | (255u << das); tB[v] = (RIuint32)eB[v] << dbs; }
		for (TUint v = 0; v < 64; v++) tG[v] = (RIuint32)eG[v] << dgs;
		for (TInt y = bnd.y; y < bnd.y + bnd.height; y++)
			{
			const int ns = PhRowSpans(clips, nclip, y, bnd.x, bnd.x + bnd.width, sp);
			const TInt j = flipY ? ity - y - 1 : y - ity;
			const RIuint16* srow = (const RIuint16*)(img->m_data + (j + srcOffY) * img->m_stride) + srcOffX - itx;
			RIuint32* drow = (RIuint32*)(dst->m_data + (y + dstOffY) * dst->m_stride) + dstOffX;
			for (int si = 0; si < ns; si++)
				for (TInt x = sp[si][0]; x < sp[si][1]; x++)
					{
					const TUint p = srow[x];
					drow[x] = tR[(p >> rs) & 31] | tG[(p >> gs) & 63] | tB[(p >> bs) & 31];
					}
			}
		}
	else
	for (TInt y = bnd.y; y < bnd.y + bnd.height; y++)
		{
		const int ns = PhRowSpans(clips, nclip, y, bnd.x, bnd.x + bnd.width, sp);
		const TInt j = flipY ? ity - y - 1 : y - ity;
		const RIuint8* srow8 = img->m_data + (j + srcOffY) * img->m_stride;
		RIuint32* drow = (RIuint32*)(dst->m_data + (y + dstOffY) * dst->m_stride);
		for (int si = 0; si < ns; si++)
			for (TInt x = sp[si][0]; x < sp[si][1]; x++)
				{
				const TInt i = (flipX ? itx - x - 1 : x - itx) + srcOffX;
				TUint sa, sr, sg, sb;
				if (bpp == 32)
					{
					const RIuint32 p = ((const RIuint32*)srow8)[i];
					sa = srcAlpha ? ((p >> as) & 255) : 255;
					sr = (p >> rs) & 255; sg = (p >> gs) & 255; sb = (p >> bs) & 255;
					}
				else
					{
					const TUint p = bpp == 16 ? ((const RIuint16*)srow8)[i] : srow8[i];
					if (lmax)
						{ sr = sg = sb = eL[(p >> ls) & lmax]; }
					else
						{
						sr = rmax ? eR[(p >> rs) & rmax] : 255;
						sg = gmax ? eG[(p >> gs) & gmax] : 255;
						sb = bmax ? eB[(p >> bs) & bmax] : 255;
						}
					sa = amax ? eA[(p >> as) & amax] : 255;
					}
				if (!srcPre && sa != 255)
					{
					sr = PhDiv255(sr * sa + 127);
					sg = PhDiv255(sg * sa + 127);
					sb = PhDiv255(sb * sa + 127);
					}
				if (multiply)
					{
					sr = PhDiv255(sr * mr + 127); sg = PhDiv255(sg * mg + 127); sb = PhDiv255(sb * mb + 127); sa = PhDiv255(sa * ma + 127);
					}
				RIuint32& q = drow[x + dstOffX];
				if (!over || sa == 255)
					{
					q = (sr << drs) | (sg << dgs) | (sb << dbs) | (sa << das);
					}
				else if (sa != 0)
					{
					const TUint ia = 255 - sa;
					const TUint dr_ = (q >> drs) & 255, dg_ = (q >> dgs) & 255, db_ = (q >> dbs) & 255, da_ = (q >> das) & 255;
					TUint orr = sr + PhDiv255(dr_ * ia + 127), og = sg + PhDiv255(dg_ * ia + 127), ob = sb + PhDiv255(db_ * ia + 127), oa = sa + PhDiv255(da_ * ia + 127);
					if (orr > 255) orr = 255;
					if (og > 255) og = 255;
					if (ob > 255) ob = 255;
					if (oa > 255) oa = 255;
					q = (orr << drs) | (og << dgs) | (ob << dbs) | (oa << das);
					}
				}
		}
#ifdef PH_RI_TIMING
	{
	const int k = same32 ? 0 : (bpp == 32 && !multiply && !flipX) || (bpp == 16 && !multiply && !flipX && !srcAlpha) ? 0 : 1;
	gBlitTicks[k] += PH_FB_NOW() - phB0;
	gBlitPix[k] += bnd.width * bnd.height;
	}
	if (multiply) gBlitMulPix += bnd.width * bnd.height;
#endif
	}
	++taken;
	if (taken == 1 || (taken & 1023) == 0)
		RDebug::Printf("PH: alf: RI fast vgDrawImage: taken %u, refused %u, calls %u (last: %dx%d at %d,%d flip %d%d, %d clip rects, %s)", taken, denied, calls, w, h, itx, ity, (int)flipX, (int)flipY, nclip, multiply ? "multiply" : "normal");
	return true;
	}

bool PhRiFastDrawImage(VGContext* c, Image* img, const Matrix3x3& m)
	{
	if (PhRiFastDrawImageImpl(c, img, m))
		return true;
	// (2026-10-28) which big draws still go to the reference pixel pipe
	static TUint n;
	if (img->m_width * img->m_height >= 16384 && n < 40)
		{
		n++;
		const Color::Descriptor& sd = img->m_desc;
		Drawable* d = c->getCurrentDrawable();
		Surface* s = d ? d->getColorBuffer() : NULL;
		const Image* di = s ? s->m_image : NULL;
		RDebug::Printf("PH: alf: RI slow vgDrawImage %dx%d m %d %d %d / %d %d %d (x1000000) persp %d, src fmt %x bpp %d a %d pre %d nl %d, dst fmt %x bpp %d a %d pre %d nl %d samples %d, mode %x blend %x mask %d ctf %d",
			img->m_width, img->m_height, (int)(m[0].x * 1000000), (int)(m[0].y * 1000000), (int)(m[0].z * 1000), (int)(m[1].x * 1000000), (int)(m[1].y * 1000000), (int)(m[1].z * 1000), (int)!m.isAffine(),
			(unsigned)sd.internalFormat, sd.bitsPerPixel, sd.alphaBits, (int)sd.isPremultiplied(), (int)sd.isNonlinear(),
			di ? (unsigned)di->m_desc.internalFormat : 0, di ? di->m_desc.bitsPerPixel : 0, di ? di->m_desc.alphaBits : 0, di ? (int)di->m_desc.isPremultiplied() : 0, di ? (int)di->m_desc.isNonlinear() : 0,
			s ? s->getNumSamples() : 0, (unsigned)c->m_imageMode, (unsigned)c->m_blendMode, (int)c->m_masking, (int)c->m_colorTransform);
		}
	return false;
	}

// ---- vgDrawPath of an axis-aligned integer rectangle with a solid colour fill (Hitchcock's CHuiVg10Gc::DrawRect: the unit rect path under translate/scale)
static TUint gRectLog;
static bool PhPathIsRect(Path* path, RIfloat corner[4][2])
	{
	const int nseg = path->getNumSegments();
	bool ok = nseg >= 4 && nseg <= 7;
	RIfloat vx[8], vy[8];
	int nv = 0, ci = 0;
	RIfloat cx = 0, cy = 0;
	const int ncoord = path->getNumCoordinates();
	for (int i = 0; ok && i < nseg; i++)
		{
		const VGPathSegment sg = Path::getPathSegment(path->m_segments[i]);
		RIfloat x = cx, y = cy;
		// getPathSegment() masks the relative bit off (0x1e): the segment byte's bit 0 says relative, the masked value equals the *_ABS enum
		const bool rel = (path->m_segments[i] & 1) != 0;
		switch (sg)
			{
		case VG_MOVE_TO_ABS: case VG_LINE_TO_ABS:
			if (ci + 2 > ncoord || (sg == VG_MOVE_TO_ABS && i != 0)) { ok = false; break; }
			x = path->getCoordinate(ci) + (rel ? cx : 0); y = path->getCoordinate(ci + 1) + (rel ? cy : 0); ci += 2; break;
		case VG_HLINE_TO_ABS: if (ci + 1 > ncoord) { ok = false; break; } x = path->getCoordinate(ci++) + (rel ? cx : 0); break;
		case VG_VLINE_TO_ABS: if (ci + 1 > ncoord) { ok = false; break; } y = path->getCoordinate(ci++) + (rel ? cy : 0); break;
		case VG_CLOSE_PATH:
			if (i != nseg - 1) ok = false;
			break;
		default:
			ok = false;
			}
		if (!ok || sg == VG_CLOSE_PATH)
			continue;
		if (nv >= 8) { ok = false; break; }
		vx[nv] = cx = x; vy[nv] = cy = y; nv++;
		}
	if (ok && nv == 5 && PhAbs(vx[4] - vx[0]) < 5e-3f && PhAbs(vy[4] - vy[0]) < 5e-3f)
		nv = 4;
	if (ok && nv == 4)
		{
		const bool a = PhAbs(vx[0] - vx[1]) < 5e-3f && PhAbs(vy[1] - vy[2]) < 5e-3f && PhAbs(vx[2] - vx[3]) < 5e-3f && PhAbs(vy[3] - vy[0]) < 5e-3f;
		const bool b = PhAbs(vy[0] - vy[1]) < 5e-3f && PhAbs(vx[1] - vx[2]) < 5e-3f && PhAbs(vy[2] - vy[3]) < 5e-3f && PhAbs(vx[3] - vx[0]) < 5e-3f;
		if (a || b)
			{
			for (int i = 0; i < 4; i++) { corner[i][0] = vx[i]; corner[i][1] = vy[i]; }
			return true;
			}
		}
	if (gRectLog < 10)
		{
		gRectLog++;
		TBuf8<80> sgs;
		for (int i = 0; i < nseg && i < 12; i++) sgs.AppendFormat(_L8("%x "), (unsigned)path->m_segments[i]);
		RDebug::Printf("PH: alf: RI fast rect: not a rect: %d segs [%S] %d coords type %d nv %d ok %d", nseg, &sgs, ncoord, (int)path->getDatatype(), nv, (int)ok);
		}
	return false;
	}

// ---- linear gradient LUT (256 entries of premultiplied sRGB 8888 bytes), cached per colour ramp
struct PhGradKey { RIfloat v[8 * 5]; int n; int spread; int pre; };
struct PhGradLut { PhGradKey key; bool used; TUint8 rgba[256][4]; };
static PhGradLut gGradLut[4];
static TUint gGradNext;
static const TUint8 (*PhGradientLut(Paint* paint))[4]
	{
	PhGradKey k;
	Mem::FillZ(&k, sizeof(k));
	const int n = paint->m_colorRampStops.size();
	if (n < 2 || n > 8)
		return NULL;
	k.n = n; k.spread = (int)paint->m_colorRampSpreadMode; k.pre = (int)paint->m_colorRampPremultiplied;
	for (int i = 0; i < n; i++)
		{
		const Paint::GradientStop& g = paint->m_colorRampStops[i];
		k.v[i * 5] = g.offset; k.v[i * 5 + 1] = g.color.r; k.v[i * 5 + 2] = g.color.g; k.v[i * 5 + 3] = g.color.b; k.v[i * 5 + 4] = g.color.a;
		}
	for (int i = 0; i < 4; i++)
		if (gGradLut[i].used && Mem::Compare((const TUint8*)&gGradLut[i].key, sizeof(k), (const TUint8*)&k, sizeof(k)) == 0)
			return gGradLut[i].rgba;
	PhGradLut& e = gGradLut[gGradNext++ & 3];
	for (int i = 0; i < 256; i++)
		{
		// point-evaluate the ramp at the entry centre (the RI filters over one pixel of gradient; for piecewise linear ramps that only differs at the stops)
		const RIfloat gr = ((RIfloat)i + 0.5f) / 256.0f;
		int si = n - 1;
		RIfloat t = 0;
		for (int j = 0; j < n - 1; j++)
			if (gr >= paint->m_colorRampStops[j].offset && gr < paint->m_colorRampStops[j + 1].offset)
				{
				const RIfloat so = paint->m_colorRampStops[j].offset, eo = paint->m_colorRampStops[j + 1].offset;
				si = j; t = (gr - so) / (eo - so);
				break;
				}
		Color sc = paint->m_colorRampStops[si].color, ec = sc;
		if (si < n - 1)
			ec = paint->m_colorRampStops[si + 1].color;
		else
			t = 0;
		if (paint->m_colorRampPremultiplied)
			{ sc.premultiply(); ec.premultiply(); }
		Color c = (1.0f - t) * sc + t * ec;
		if (!paint->m_colorRampPremultiplied)
			c.premultiply();
		RIfloat ch[4] = { c.r, c.g, c.b, c.a };
		for (int j = 0; j < 4; j++)
			{
			RIfloat v = ch[j] * 255.0f + 0.5f;
			e.rgba[i][j] = (TUint8)(v < 0 ? 0 : v > 255 ? 255 : (TInt)v);
			}
		}
	e.key = k; e.used = true;
	return e.rgba;
	}

static inline TInt PhGradIndex(RIfloat g, int spread)
	{
	if (spread == VG_COLOR_RAMP_SPREAD_PAD)
		return g <= 0 ? 0 : g >= 1 ? 255 : (TInt)(g * 256.0f);
	TInt fl = (TInt)g;
	if (g < (RIfloat)fl) fl--;
	g -= (RIfloat)fl;
	if (spread == VG_COLOR_RAMP_SPREAD_REFLECT && (fl & 1))
		g = 1.0f - g;
	TInt gi = (TInt)(g * 256.0f);
	return gi > 255 ? 255 : gi;
	}

static const TUint8 gWhitePx[4] = { 255, 255, 255, 255 };

bool PhRiFastFillRect(VGContext* c, VGPath vgpath, const Matrix3x3& m, VGbitfield paintModes)
	{
	static TUint taken;
	const TUint calls = ++gFillCalls;
	if ((calls & 63) == 1)
		{
		RDebug::Printf("PH: alf: RI fast rect: vgDrawPath calls %u taken %u; refused: modes %u xform %u blend %u paint %u (null %u grad %u) surf %u",
			calls, taken, gFillDeny[0], gFillDeny[1], gFillDeny[2], gFillDeny[3], gFillDeny[10], gFillDeny[11], gFillDeny[4]);
		RDebug::Printf("PH: alf: RI fast rect (cont): dst-format %u not-rect %u shear %u fractional %u scissor %u", gFillDeny[5], gFillDeny[6], gFillDeny[7], gFillDeny[8], gFillDeny[9]);
		}
	if (paintModes != VG_FILL_PATH) { ++gFillDeny[0]; return false; }
	if (c->m_masking || c->m_colorTransform || !m.isAffine()) { ++gFillDeny[1]; return false; }
	if (c->m_blendMode != VG_BLEND_SRC && c->m_blendMode != VG_BLEND_SRC_OVER) { ++gFillDeny[2]; return false; }
	Paint* paint = (Paint*)PHE_WSP(c->m_fillPaint);
	const bool grad = paint && paint->m_paintType == VG_PAINT_TYPE_LINEAR_GRADIENT;
	if (!paint || (paint->m_paintType != VG_PAINT_TYPE_COLOR && !grad))
		{
		++gFillDeny[3];
		if (!paint) ++gFillDeny[10]; else ++gFillDeny[11];
		static TUint pl;
		if (paint && pl < 4) { pl++; RDebug::Printf("PH: alf: RI fast rect: refused paint type %x", (unsigned)paint->m_paintType); }
		return false;
		}
	Drawable* d = c->getCurrentDrawable();
	if (!d) { ++gFillDeny[4]; return false; }
	Surface* s = d->getColorBuffer();
	if (!s || s->getNumSamples() != 1) { ++gFillDeny[4]; return false; }
	Image* dst = s->m_image;
	const Color::Descriptor& dsd = dst->m_desc;
	if (!dst->m_data || dsd.bitsPerPixel != 32 || dsd.redBits != 8 || dsd.greenBits != 8 || dsd.blueBits != 8 || dsd.alphaBits != 8 || !dsd.isPremultiplied() || dsd.isLuminance() || !dsd.isNonlinear())
		{ ++gFillDeny[5]; return false; }
	RIfloat cn[4][2];
	if (!PhPathIsRect((Path*)PHE_WSP(vgpath), cn))
		{ ++gFillDeny[6]; return false; }
	if (PhAbs(m[0].y) > 1e-3f || PhAbs(m[1].x) > 1e-3f)
		{ ++gFillDeny[7]; return false; }
	RIfloat xs[4], ys[4];
	for (int i = 0; i < 4; i++)
		{
		xs[i] = m[0].x * cn[i][0] + m[0].z;
		ys[i] = m[1].y * cn[i][1] + m[1].z;
		}
	RIfloat xmin = xs[0], xmax = xs[0], ymin = ys[0], ymax = ys[0];
	for (int i = 1; i < 4; i++)
		{
		if (xs[i] < xmin) xmin = xs[i];
		if (xs[i] > xmax) xmax = xs[i];
		if (ys[i] < ymin) ymin = ys[i];
		if (ys[i] > ymax) ymax = ys[i];
		}
	const TInt ix0 = PhRound(xmin), ix1 = PhRound(xmax), iy0 = PhRound(ymin), iy1 = PhRound(ymax);
	if (PhAbs(xmin - ix0) > 8e-3f || PhAbs(xmax - ix1) > 8e-3f || PhAbs(ymin - iy0) > 8e-3f || PhAbs(ymax - iy1) > 8e-3f)
		{ ++gFillDeny[8]; return false; }			// fractional edges: anti-aliased coverage -> reference path
	// the paint colour in the destination's premultiplied space
	Color pc = paint->m_paintColor;
	pc.convert(Color::sRGBA_PRE);
	TUint pr = (TUint)(pc.r * 255.0f + 0.5f), pg = (TUint)(pc.g * 255.0f + 0.5f), pb = (TUint)(pc.b * 255.0f + 0.5f), pa = (TUint)(pc.a * 255.0f + 0.5f);
	if (pr > 255) pr = 255;
	if (pg > 255) pg = 255;
	if (pb > 255) pb = 255;
	if (pa > 255) pa = 255;
	const int sw = s->getWidth(), sh = s->getHeight();
	Rectangle clips[KMaxClips];
	int nclip = 0;
	if (c->m_scissoring)
		{
		const int n = c->m_scissor.size();
		if (n > KMaxClips)
			{ ++gFillDeny[9]; return false; }
		for (int i = 0; i < n; i++)
			if (c->m_scissor[i].width > 0 && c->m_scissor[i].height > 0)
				clips[nclip++] = c->m_scissor[i];
		}
	else
		{
		clips[0].x = 0; clips[0].y = 0; clips[0].width = sw; clips[0].height = sh;
		nclip = 1;
		}
	const TUint8 (*lut)[4] = NULL;
	RIfloat gdx = 0, gdy = 0, gc = 0;
	if (grad)
		{
		Matrix3x3 s2p = m * c->m_fillPaintToUser;
		Vector2 p0 = paint->m_linearGradientPoint0, p1 = paint->m_linearGradientPoint1;
		Vector2 dl = p1 - p0;
		const RIfloat dd = dl.x * dl.x + dl.y * dl.y;
		if (!s2p.invert() || dd <= 0.0f || (lut = PhGradientLut(paint)) == NULL)
			{ ++gFillDeny[11]; return false; }
		s2p[2].set(0, 0, 1);
		Vector2 zero = affineTransform(s2p, Vector2(0, 0));
		gdx = (s2p[0][0] * dl.x + s2p[1][0] * dl.y) / dd;
		gdy = (s2p[0][1] * dl.x + s2p[1][1] * dl.y) / dd;
		gc = ((zero.x - p0.x) * dl.x + (zero.y - p0.y) * dl.y) / dd + 0.5f * (gdx + gdy);
		}
	if (PhvgSurfaceGpu(s))
		{
		Rectangle bnd; bnd.x = 0; bnd.y = 0; bnd.width = sw; bnd.height = sh;
		Rectangle fr; fr.x = ix0; fr.y = iy0; fr.width = ix1 - ix0; fr.height = iy1 - iy0;
		bnd.intersect(fr);
		if (bnd.width <= 0 || bnd.height <= 0)
			return true;
		int rects[64][4];
		const int nr = PhBandRects(clips, nclip, bnd, rects, 64);
		if (nr == 0)
			return true;
		int r = 0;
		if (nr > 0 && !grad)
			{
			const float M[6] = { (float)(ix1 - ix0), 0.0f, (float)ix0, 0.0f, (float)(iy1 - iy0), (float)iy0 };
			const float mul[4] = { pr / 255.0f, pg / 255.0f, pb / 255.0f, pa / 255.0f };
			r = PhvgDrawImage(s, &gWhitePx, 1, 1, 1u, M, c->m_blendMode == VG_BLEND_SRC, mul, &rects[0][0], nr, NULL);
			if (r == -2)
				r = PhvgDrawImage(s, &gWhitePx, 1, 1, 1u, M, c->m_blendMode == VG_BLEND_SRC, mul, &rects[0][0], nr, gWhitePx);
			}
		else if (nr > 0 && grad && (PhAbs(gdx) < 1e-6f || PhAbs(gdy) < 1e-6f))
			{
			// a ramp varying along one axis only: a 1 x h (or w x 1) texture of the per-pixel colours, stretched over the rectangle
			const bool vertical = PhAbs(gdx) < 1e-6f;
			const int n = vertical ? iy1 - iy0 : ix1 - ix0;
			TUint8* tex = n > 0 && n <= 4096 ? (TUint8*)PhScratchAlloc(n * 4) : NULL;
			if (tex)
				{
				const int spread = (int)paint->m_colorRampSpreadMode;
				for (int i = 0; i < n; i++)
					{
					const RIfloat g = vertical ? gc + gdy * (RIfloat)(iy0 + i) : gc + gdx * (RIfloat)(ix0 + i);
					Mem::Copy(tex + i * 4, lut[PhGradIndex(g, spread)], 4);
					}
				const TUint hash = PhHashWords(tex, 1, n * 4, n * 4) ^ (TUint)(vertical ? 0x5bd1e995 : 0x1b873593);
				const void* key = (const void*)(0x80000000u | (hash & 0x7fffffffu));
				const float M[6] = { vertical ? (float)(ix1 - ix0) : 1.0f, 0.0f, (float)ix0, 0.0f, vertical ? 1.0f : (float)(iy1 - iy0), (float)iy0 };
				const float one[4] = { 1, 1, 1, 1 };
				const int tw = vertical ? 1 : n, th = vertical ? n : 1;
				const int bs = c->m_blendMode == VG_BLEND_SRC;
				r = PhvgDrawImage(s, key, tw, th, hash, M, bs, one, &rects[0][0], nr, NULL);
				if (r == -2)
					r = PhvgDrawImage(s, key, tw, th, hash, M, bs, one, &rects[0][0], nr, tex);
				PhScratchFree(tex);
				}
			}
		if (r == 1)
			{
			++taken; ++gGpuFill;
			PhGpuReport();
			return true;
			}
		++gGpuFillDecl;
		PhGpuReport();
		}
	PhvgCpuAccess(s, true);
	const TUint drs = dsd.redShift, dgs = dsd.greenShift, dbs = dsd.blueShift, das = dsd.alphaShift;
	const RIuint32 packed = (pr << drs) | (pg << dgs) | (pb << dbs) | (pa << das);
	const bool over = c->m_blendMode == VG_BLEND_SRC_OVER && pa != 255;
	if (grad)
		{
		const bool gover = c->m_blendMode == VG_BLEND_SRC_OVER;
		const int spread = (int)paint->m_colorRampSpreadMode;
		Rectangle bnd; bnd.x = 0; bnd.y = 0; bnd.width = sw; bnd.height = sh;
		Rectangle fr; fr.x = ix0; fr.y = iy0; fr.width = ix1 - ix0; fr.height = iy1 - iy0;
		bnd.intersect(fr);
		int sp[KMaxClips][2];
		for (TInt y = bnd.y; y < bnd.y + bnd.height; y++)
			{
			const int ns = PhRowSpans(clips, nclip, y, bnd.x, bnd.x + bnd.width, sp);
			RIuint32* drow = (RIuint32*)(dst->m_data + (y + dst->m_storageOffsetY) * dst->m_stride) + dst->m_storageOffsetX;
			for (int si = 0; si < ns; si++)
				for (TInt x = sp[si][0]; x < sp[si][1]; x++)
					{
					RIfloat g = gc + gdx * (RIfloat)x + gdy * (RIfloat)y;
					const TInt gi = PhGradIndex(g, spread);
					const TUint8* e = lut[gi];
					const TUint sr = e[0], sg = e[1], sb = e[2], sa = e[3];
					RIuint32& q = drow[x];
					if (!gover || sa == 255)
						q = (sr << drs) | (sg << dgs) | (sb << dbs) | (sa << das);
					else if (sa != 0)
						{
						const TUint ia = 255 - sa;
						TUint orr = sr + PhDiv255(((q >> drs) & 255) * ia + 127), og = sg + PhDiv255(((q >> dgs) & 255) * ia + 127);
						TUint ob = sb + PhDiv255(((q >> dbs) & 255) * ia + 127), oa = sa + PhDiv255(((q >> das) & 255) * ia + 127);
						if (orr > 255) orr = 255;
						if (og > 255) og = 255;
						if (ob > 255) ob = 255;
						if (oa > 255) oa = 255;
						q = (orr << drs) | (og << dgs) | (ob << dbs) | (oa << das);
						}
					}
			}
		++taken;
		return true;
		}
	{
	Rectangle bnd; bnd.x = 0; bnd.y = 0; bnd.width = sw; bnd.height = sh;
	Rectangle fr; fr.x = ix0; fr.y = iy0; fr.width = ix1 - ix0; fr.height = iy1 - iy0;
	bnd.intersect(fr);
	int sp[KMaxClips][2];
	const TUint ia = 255 - pa;
	for (TInt y = bnd.y; y < bnd.y + bnd.height; y++)
		{
		const int ns = PhRowSpans(clips, nclip, y, bnd.x, bnd.x + bnd.width, sp);
		RIuint32* drow = (RIuint32*)(dst->m_data + (y + dst->m_storageOffsetY) * dst->m_stride) + dst->m_storageOffsetX;
		for (int si = 0; si < ns; si++)
			{
			if (!over)
				for (TInt x = sp[si][0]; x < sp[si][1]; x++)
					drow[x] = packed;
			else
				for (TInt x = sp[si][0]; x < sp[si][1]; x++)
					{
					const RIuint32 q = drow[x];
					TUint orr = pr + PhDiv255(((q >> drs) & 255) * ia + 127), og = pg + PhDiv255(((q >> dgs) & 255) * ia + 127);
					TUint ob = pb + PhDiv255(((q >> dbs) & 255) * ia + 127), oa = pa + PhDiv255(((q >> das) & 255) * ia + 127);
					if (orr > 255) orr = 255;
					if (og > 255) og = 255;
					if (ob > 255) ob = 255;
					if (oa > 255) oa = 255;
					drow[x] = (orr << drs) | (og << dgs) | (ob << dbs) | (oa << das);
					}
			}
		}
	}
	++taken;
	if (taken == 1 || (taken & 1023) == 0)
		RDebug::Printf("PH: alf: RI fast rect fill: taken %u of %u calls (last %d,%d-%d,%d colour %08x)", taken, calls, ix0, iy0, ix1, iy1, (unsigned)packed);
	return true;
	}
}
