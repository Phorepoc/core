/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later */

// ph_colormatrix.h -- OURS: vgColorMatrix from one 8:8:8:8 image to another, both sRGB, the filter in sRGB without premultiplication (OpenVG's defaults).
// The window effects dim, fade and tint whole windows with it. The reference reads, converts, multiplies and writes every pixel through a colour object in
// floating point: more than two seconds for a screen of 720x1280 pixels on a phone. Here:
//  - a pixel equal to the one before it gets the same result (most of a user interface is flat),
//  - solid pixels go through three tables where no channel depends on another (brightness, contrast),
//  - all others are worked out like the reference does, without its conversions back and forth.
#ifndef PH_COLORMATRIX_H
#define PH_COLORMATRIX_H

struct TPhPixelFormat			// 32 bits a pixel, 8 bits a channel
	{
	int iR, iG, iB, iA;			// shifts
	bool iAlpha;				// has an alpha channel (else every pixel is solid)
	bool iPre;					// premultiplied
	};

class TPhColorMatrix
	{
public:
	// aM = OpenVG's 20 numbers: aM[out + 4 * in], the last four are added
	void Set(const float* aM, const TPhPixelFormat& aSrc, const TPhPixelFormat& aDst)
		{
		iS = aSrc;
		iD = aDst;
		for (int i = 0; i < 20; i++)
			iM[i] = aM[i];
		iTables = aM[3] == 0.0f && aM[7] == 0.0f && aM[11] == 0.0f;
		for (int in = 0; in < 3; in++)
			for (int out = 0; out < 3; out++)
				if (out != in && aM[out + 4 * in] != 0.0f)
					iTables = false;
		if (!iTables)
			return;
		const float da = Clamp(aM[15] + aM[19]);
		const float f = iD.iPre ? da : 1.0f;
		const int shift[3] = { iD.iR, iD.iG, iD.iB };
		for (int c = 0; c < 3; c++)
			for (int v = 0; v < 256; v++)
				iTab[c][v] = Round(Clamp(aM[c + 4 * c] * ((float)v * Unit()) + (aM[c + 12] + aM[c + 16])) * f) << shift[c];
		iSolid = iD.iAlpha ? Round(da) << iD.iA : 0;
		}

	void Row(unsigned int* aDst, const unsigned int* aSrc, int aCount) const
		{
		if (aCount <= 0)
			return;
		unsigned int last = ~aSrc[0], res = 0;
		for (int i = 0; i < aCount; i++)
			{
			const unsigned int p = aSrc[i];
			if (p != last)
				{
				last = p;
				const unsigned int a = iS.iAlpha ? (p >> iS.iA) & 255 : 255;
				const unsigned int r = (p >> iS.iR) & 255, g = (p >> iS.iG) & 255, b = (p >> iS.iB) & 255;
				res = a == 255 && iTables ? (iTab[0][r] | iTab[1][g] | iTab[2][b] | iSolid) : Pixel(a, r, g, b);
				}
			aDst[i] = res;
			}
		}

private:
	static float Unit() { return 1.0f / 255.0f; }
	static float Clamp(float aV) { return aV > 0.0f ? (aV < 1.0f ? aV : 1.0f) : 0.0f; }
	static unsigned int Round(float aV) { return (unsigned int)(int)(aV * 255.0f + 0.5f); }

	unsigned int Pixel(int a, int r, int g, int b) const
		{
		float k = Unit();
		if (iS.iPre)
			{
			if (r > a) r = a;
			if (g > a) g = a;
			if (b > a) b = a;
			k = a ? 1.0f / (float)a : 0.0f;
			}
		const float fr = (float)r * k, fg = (float)g * k, fb = (float)b * k, fa = (float)a * Unit();
		const float* const m = iM;
		const float da = Clamp(m[3] * fr + m[7] * fg + m[11] * fb + m[15] * fa + m[19]);
		const float f = iD.iPre ? da : 1.0f;
		return (Round(Clamp(m[0] * fr + m[4] * fg + m[8] * fb + m[12] * fa + m[16]) * f) << iD.iR) |
			(Round(Clamp(m[1] * fr + m[5] * fg + m[9] * fb + m[13] * fa + m[17]) * f) << iD.iG) |
			(Round(Clamp(m[2] * fr + m[6] * fg + m[10] * fb + m[14] * fa + m[18]) * f) << iD.iB) |
			(iD.iAlpha ? Round(da) << iD.iA : 0);
		}

	TPhPixelFormat iS, iD;
	float iM[20];
	bool iTables;
	unsigned int iTab[3][256];
	unsigned int iSolid;
	};

#endif
