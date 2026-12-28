// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// bootframe.h -- OURS: draws one frame of the start-up animation, at any size, from bootanim.dat. No system calls and no floating point
// after Init(): tests/preview.cpp builds the same code on a computer. Every length in the data is in units of a 1080x2160 picture.
// The animation is Etesian's (NOTICE): an oval glow, round rings with a lit upper edge, two drops beside the word, a vignette over all of it;
// the word's soft shadow darkens that, and the word and its glow are added.
#ifndef PHE_BOOTFRAME_H
#define PHE_BOOTFRAME_H
#ifndef PHE_BOOT_OWN_LIB														// (bootanim_app.h has them from the system's user library)
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define PHE_ALLOC malloc
#define PHE_ALLOCZ calloc
#define PHE_FREE free
#define PHE_SQRT sqrtf
#define PHE_EXP expf
#endif

class TPheBootFrame
	{
public:
	enum { KGlow = 90, KRing = 330, KDrop = 220, KFine = 4, KScaleOne = 4096, KNoise = 4096 };
	struct THeader { char iMagic[4]; uint16_t iLoop, iEnd, iFps, iWordW, iWordH, iWordCap; };	// frames of the loop and of the end; the word's picture and the height of its capitals
	struct TFrame { int16_t iGlow[KGlow], iRing[KRing], iEdge[KRing], iDrop[KDrop], iDropEdge[KDrop]; uint16_t iWordLevel, iWordGlow, iWordScale, iPad; };	// levels in 1/256, the word's in 1/64
	struct TLayer { uint8_t* iBits; int iW, iH; };

	TPheBootFrame() { Clear(); }
	~TPheBootFrame() { Close(); }
	void Clear() { char* p = (char*)this; for (unsigned i = 0; i < sizeof(*this); i++) p[i] = 0; }
	void Close() { PHE_FREE(iGrid); PHE_FREE(iRows); PHE_FREE(iNoise); PHE_FREE(iWord.iBits); PHE_FREE(iHalo.iBits); PHE_FREE(iShade.iBits); Clear(); }
	int LoopFrames() const { return iHead->iLoop; }
	int Frames() const { return iHead->iLoop + iHead->iEnd; }
	int Fps() const { return iHead->iFps; }
	// The word's picture in the data, or another one of the same kind (grey, 255 = letter) whose capitals are aCap pixels high
	bool Init(const void* aData, int aBytes, int aW, int aH)
		{
		iHead = (const THeader*)aData;
		if (aBytes < (int)sizeof(THeader) || iHead->iMagic[0] != 'P' || iHead->iMagic[1] != 'B' || iHead->iMagic[2] != 'A' || iHead->iMagic[3] != '1' || aW < 32 || aH < 32 || !iHead->iLoop || !iHead->iEnd)
			return false;
		iFrame = (const TFrame*)(iHead + 1);
		const uint8_t* word = (const uint8_t*)(iFrame + Frames());
		if (aBytes < (word - (const uint8_t*)aData) + iHead->iWordW * iHead->iWordH)
			return false;
		iW = aW; iH = aH;
		return Grid() && SetWord(word, iHead->iWordW, iHead->iWordH, iHead->iWordCap);
		}
	bool SetWord(const uint8_t* aBits, int aW, int aH, int aCap)
		{
		// kept at the largest size the animation shows; 55 = the height of the capitals in units, at scale 1
		float k = 55.f * iUnit * MaxScale() / aCap;
		if (aW * k > iW * .84f)													// (a long word of the user's)
			k = iW * .84f / aW;
		int w = (int)(aW * k + .5f), h = (int)(aH * k + .5f), rim = (int)(56 * iUnit * MaxScale() + 1);
		TLayer l = { 0, w + 2 * rim, h + 2 * rim };
		l.iBits = (uint8_t*)PHE_ALLOCZ(l.iW, l.iH);
		if (!l.iBits || w < 1 || h < 1)
			return false;
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
				l.iBits[(y + rim) * l.iW + x + rim] = Area(aBits, aW, aH, x / k, y / k, (x + 1) / k, (y + 1) / k);
		PHE_FREE(iWord.iBits); PHE_FREE(iHalo.iBits); PHE_FREE(iShade.iBits);
		iWord = l; iHalo = Blur(l, 14 * iUnit * MaxScale()); iShade = Blur(l, 14 * iUnit * MaxScale());
		if (!iHalo.iBits || !iShade.iBits)
			return false;
		int top = 1;
		for (int i = 0; i < l.iW * l.iH; i++)
			if (iShade.iBits[i] > top) top = iShade.iBits[i];
		for (int i = 0; i < l.iW * l.iH; i++)									// the darkest place of the shadow keeps a quarter of the light
			iShade.iBits[i] = (uint8_t)(iShade.iBits[i] * 192 / top);
		return true;
		}
	// aDst: 32 bits a pixel, aStride bytes a line; aFade: 0..256
	void Draw(int aFrame, uint32_t* aDst, int aStride, int aFade = 256)
		{
		const TFrame& f = iFrame[aFrame];
		Fine(f.iGlow, KGlow, iGlow); Fine(f.iRing, KRing, iRing); Fine(f.iEdge, KRing, iEdge); Fine(f.iDrop, KDrop, iDrop); Fine(f.iDropEdge, KDrop, iDropEdge);
		iSeed = iSeed * 1103515245u + 12345u;
		int have = -1;
		int16_t* a = iRows; int16_t* b = iRows + iGw + 1; int16_t* line = iRows + 2 * (iGw + 1);
		const int ww = iWord.iW * f.iWordScale / (int)(KScaleOne * MaxScale()), wh = iWord.iH * f.iWordScale / (int)(KScaleOne * MaxScale());
		const int wx = (iW - ww) / 2, wy = (iH - wh) / 2, drop = (int)(26 * iUnit + .5f);
		const int step = (int)(65536 * MaxScale() * KScaleOne / f.iWordScale);
		for (int y = 0; y < iH; y++)
			{
			int g = y >> iShift;
			if (g != have)
				{
				if (have >= 0 && g == have + 1) { int16_t* t = a; a = b; b = t; } else Row(g, a);
				Row(g + 1 < iGh ? g + 1 : g, b); have = g;
				}
			if (iShift && (y & 1))
				for (int x = 0; x <= iGw; x++) line[x] = (int16_t)((a[x] + b[x]) >> 1);
			else
				for (int x = 0; x <= iGw; x++) line[x] = a[x];
			uint32_t* d = (uint32_t*)((char*)aDst + y * aStride);
			const uint8_t* noise = iNoise + ((iSeed >> 8) + y * 977) % (KNoise - 1);
			int n = 0;
			const bool words = y >= wy && y < wy + wh + drop;
			for (int x = 0; x < iW; x++)
				{
				int gx = x >> iShift; if (gx >= iGw) gx = 2 * iGw - 1 - gx; if (gx < 0) gx = 0;
				int v = line[gx];
				if (iShift && (x & 1))
					{
					int g2 = (x >> 1) + 1; if (g2 >= iGw) g2 = 2 * iGw - 1 - g2; if (g2 < 0) g2 = 0;
					v = (v + line[g2]) >> 1;
					}
				if (words && x >= wx && x < wx + ww)
					{
					int sx = (x - wx) * step;
					v -= (v * Sample(iShade, sx, (y - drop - wy) * step)) >> 8;
					v += (Sample(iWord, sx, (y - wy) * step) * f.iWordLevel + Sample(iHalo, sx, (y - wy) * step) * f.iWordGlow) / 64;
					}
				v = ((v * aFade) >> 8) + noise[n]; n = (n + 1) & 1023;		// one level of noise: no bands in the dark gradients
				v >>= 8;
				v = v < 0 ? 0 : v > 255 ? 255 : v;
				d[x] = 0xff000000u | (uint32_t)(v * 0x010101);
				}
			}
		}
private:
	static float MaxScale() { return 1.125f; }
	struct TPoint8 { uint16_t iGlow, iRing, iLeft, iRight; int8_t iUp, iLeftUp, iRightUp; uint8_t iLight; };

	static float Smooth(float a, float b, float v) { float t = (v - a) / (b - a); t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }
	static int Idx(float v, int n) { int i = (int)(v * KFine + .5f); return i > (n - 1) * KFine ? (n - 1) * KFine : i; }
	bool Grid()
		{
		iUnit = (iW < iH ? iW : iH) / 1080.f;
		iShift = iW * iH > 360 * 1280 ? 1 : 0;									// large screens: the background at half the resolution
		iGw = ((iW >> iShift) + 1) / 2; iGh = (iH + iShift) >> iShift;
		iGrid = (TPoint8*)PHE_ALLOC(iGw * iGh * sizeof(TPoint8));
		iRows = (int16_t*)PHE_ALLOCZ(3 * (iGw + 1), sizeof(int16_t));
		iNoise = (uint8_t*)PHE_ALLOC(KNoise + 2048);
		if (!iGrid || !iRows || !iNoise)
			return false;
		for (int i = 0; i < KNoise + 2048; i++)
			iNoise[i] = (uint8_t)((iSeed = iSeed * 1103515245u + 12345u) >> 20);
		const float bottom = iW > iH ? .2f : .16f, top = iW > iH ? .2f : .24f, side = iW > iH ? 0 : .75f;
		for (int j = 0; j < iGh; j++)
			for (int i = 0; i < iGw; i++)
				{
				float px = (i << iShift) + .5f, py = (j << iShift) + .5f;
				float x = (px - iW / 2.f) / iUnit, y = (py - iH / 2.f) / iUnit;		// from the word's centre
				float r = PHE_SQRT(x * x + (y + 6) * (y + 6) / (1.02f * 1.02f));
				float l = PHE_SQRT((x + 520) * (x + 520) + (y - 2) * (y - 2)), q = PHE_SQRT((x - 520) * (x - 520) + (y - 2) * (y - 2));
				TPoint8& p = iGrid[j * iGw + i];
				p.iGlow = (uint16_t)Idx(PHE_SQRT(x * x + y * y / (1.3f * 1.3f)) / 16, KGlow);
				p.iRing = (uint16_t)Idx(r / 4, KRing); p.iLeft = (uint16_t)Idx(l / 4, KDrop); p.iRight = (uint16_t)Idx(q / 4, KDrop);
				p.iUp = (int8_t)(-(y + 6) / (r < 1 ? 1 : r) * 124); p.iLeftUp = (int8_t)(-(y - 2) / (l < 1 ? 1 : l) * 127); p.iRightUp = (int8_t)(-(y - 2) / (q < 1 ? 1 : q) * 127);
				p.iLight = (uint8_t)(255 * Smooth(0, top, py / iH) * Smooth(1, 1 - bottom, py / iH) * (side + (1 - side) * Smooth(0, .18f, px / iW) * Smooth(1, .82f, px / iW)));
				}
		return true;
		}
	static void Fine(const int16_t* a, int n, int16_t* aOut)
		{
		for (int i = 0; i < n - 1; i++)
			for (int k = 0; k < KFine; k++)
				*aOut++ = (int16_t)((a[i] * (KFine - k) + a[i + 1] * k) / KFine);
		*aOut = a[n - 1];
		}
	void Row(int aG, int16_t* aOut) const
		{
		const TPoint8* p = iGrid + aG * iGw;
		for (int i = 0; i < iGw; i++, p++)
			{
			int v = iGlow[p->iGlow] + iRing[p->iRing] + iDrop[p->iLeft] + iDrop[p->iRight]
				+ ((iEdge[p->iRing] * p->iUp + iDropEdge[p->iLeft] * p->iLeftUp + iDropEdge[p->iRight] * p->iRightUp) >> 7);
			aOut[i] = (int16_t)((v * p->iLight) >> 8);
			}
		aOut[iGw] = aOut[iGw - 1];
		}
	static int Sample(const TLayer& l, int aX, int aY)							// 16.16, between four pixels
		{
		int x = aX >> 16, y = aY >> 16;
		if (aX < 0 || aY < 0 || x >= l.iW - 1 || y >= l.iH - 1)
			return 0;
		int fx = (aX >> 8) & 255, fy = (aY >> 8) & 255;
		const uint8_t* p = l.iBits + y * l.iW + x;
		return ((p[0] * (256 - fx) + p[1] * fx) * (256 - fy) + (p[l.iW] * (256 - fx) + p[l.iW + 1] * fx) * fy) >> 16;
		}
	static uint8_t Area(const uint8_t* aBits, int aW, int aH, float x0, float y0, float x1, float y1)
		{
		float sum = 0, all = 0;
		for (int y = (int)y0; y < y1 && y < aH; y++)
			for (int x = (int)x0; x < x1 && x < aW; x++)
				{
				float w = ((x + 1 < x1 ? x + 1 : x1) - (x > x0 ? x : x0)) * ((y + 1 < y1 ? y + 1 : y1) - (y > y0 ? y : y0));
				sum += w * aBits[y * aW + x]; all += w;
				}
		return (uint8_t)(all > 0 ? sum / all + .5f : 0);
		}
	static TLayer Blur(const TLayer& a, float aSigma)							// a Gaussian, one direction after the other
		{
		TLayer o = { (uint8_t*)PHE_ALLOC(a.iW * a.iH), a.iW, a.iH };
		uint8_t* t = (uint8_t*)PHE_ALLOC(a.iW * a.iH);
		int r = (int)(3 * aSigma + 1), sum = 0; if (r > 127) r = 127;
		int k[128];
		for (int i = 0; i <= r; i++) { k[i] = (int)(4096 * PHE_EXP(-.5f * i * i / (aSigma * aSigma))); sum += i ? 2 * k[i] : k[i]; }
		if (o.iBits && t)
			for (int pass = 0; pass < 2; pass++)
				{
				const uint8_t* s = pass ? t : a.iBits; uint8_t* d = pass ? o.iBits : t;
				const int n = pass ? a.iH : a.iW, m = pass ? a.iW : a.iH, st = pass ? a.iW : 1, ot = pass ? 1 : a.iW;
				for (int j = 0; j < m; j++)
					for (int i = 0; i < n; i++)
						{
						int v = 0;
						for (int q = -r; q <= r; q++)
							if (i + q >= 0 && i + q < n) v += s[j * ot + (i + q) * st] * k[q < 0 ? -q : q];
						d[j * ot + i * st] = (uint8_t)((v + sum / 2) / sum);
						}
				}
		PHE_FREE(t);
		return o;
		}

	const THeader* iHead; const TFrame* iFrame;
	int iW, iH, iShift, iGw, iGh; float iUnit;
	TPoint8* iGrid; int16_t* iRows; uint8_t* iNoise; uint32_t iSeed;
	TLayer iWord, iHalo, iShade;
	int16_t iGlow[KGlow * KFine], iRing[KRing * KFine], iEdge[KRing * KFine], iDrop[KDrop * KFine], iDropEdge[KDrop * KFine];
	};
#endif
