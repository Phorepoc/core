// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// preview.cpp -- the start-up animation on a computer: preview DATA WIDTH HEIGHT OUT.raw [FRAME...]  (grey, one byte a pixel; all frames without a list)
#include <stdio.h>
#include <time.h>
#include "../bootframe.h"

int main(int argc, char** argv)
	{
	FILE* f = fopen(argv[1], "rb");
	if (argc < 5 || !f) return 2;
	fseek(f, 0, SEEK_END); int n = (int)ftell(f); rewind(f);
	void* data = malloc(n);
	if (fread(data, 1, n, f) != (size_t)n) return 2;
	fclose(f);
	const int w = atoi(argv[2]), h = atoi(argv[3]);
	static TPheBootFrame a;
	if (a.Init(data, n / 2, w, h)) { puts("FAIL: a cut file was taken"); return 1; }
	a.Close();
	if (!a.Init(data, n, w, h)) { puts("FAIL: Init"); return 1; }
	uint32_t* p = (uint32_t*)malloc(w * h * 4); uint8_t* g = (uint8_t*)malloc(w * h);
	FILE* o = fopen(argv[4], "wb");
	const int count = argc > 5 ? argc - 5 : a.Frames();
	clock_t t = clock();
	for (int i = 0; i < count; i++)
		{
		a.Draw(argc > 5 ? atoi(argv[5 + i]) : i, p, w * 4);
		for (int k = 0; k < w * h; k++) g[k] = (uint8_t)p[k];
		fwrite(g, 1, w * h, o);
		}
	printf("%d frames %dx%d, %.2f ms each\n", count, w, h, 1000. * (clock() - t) / CLOCKS_PER_SEC / count);
	fclose(o); free(p); free(g); free(data);
	return 0;
	}
