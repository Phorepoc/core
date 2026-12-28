// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// seed.h -- the first user of a ready cloud disk. Such a disk has no user with a password: at its first start the system in it
// looks for a small disk labelled CIDATA with the files user-data and meta-data ("NoCloud"; cloud-init in most distributions,
// tiny-cloud in Alpine Linux). MakeSeed() writes such a disk: FAT12, 64 KB, no partition table. The password is in it only as
// the hash that the guest keeps too (SHA-512 crypt, "$6$").
// Portable: compiled by the host test (tests/run.sh), which compares it with openssl, mtools and fsck.
// Provenance: derived: new code (Phorepoc) from FIPS 180-4, the published description of SHA-crypt and the FAT layout.
#ifndef PHEMACHINES_SEED_H
#define PHEMACHINES_SEED_H

typedef unsigned char TSeed8;
typedef unsigned long long TSeed64;

class TSha512
	{
public:
	TSha512() { Start(); }
	void Start()
		{
		static const TSeed64 KStart[8] = {
		0x6a09e667f3bcc908ull, 0xbb67ae8584caa73bull, 0x3c6ef372fe94f82bull, 0xa54ff53a5f1d36f1ull,
		0x510e527fade682d1ull, 0x9b05688c2b3e6c1full, 0x1f83d9abfb41bd6bull, 0x5be0cd19137e2179ull };
		for (int i = 0; i < 8; ++i) iH[i] = KStart[i];
		iLength = 0;
		}
	void Add(const void* aData, unsigned aLength)
		{
		const TSeed8* p = (const TSeed8*)aData;
		for (unsigned i = 0; i < aLength; ++i)
			{
			iBlock[iLength++ & 127] = p[i];
			if (!(iLength & 127)) Block();
			}
		}
	void End(TSeed8* aHash)					// 64 bytes; the object starts anew
		{
		const TSeed64 bits = iLength * 8;
		const TSeed8 one = 0x80, zero = 0;
		Add(&one, 1);
		while ((iLength & 127) != 112) Add(&zero, 1);
		for (int i = 0; i < 8; ++i) Add(&zero, 1);		// the upper half of the 128 bit length
		TSeed8 n[8];
		for (int i = 0; i < 8; ++i) n[i] = (TSeed8)(bits >> (56 - 8 * i));
		Add(n, 8);
		for (int i = 0; i < 64; ++i) aHash[i] = (TSeed8)(iH[i / 8] >> (56 - i % 8 * 8));
		Start();
		}
private:
	static TSeed64 Turn(TSeed64 a, int n) { return a >> n | a << (64 - n); }
	void Block()
		{
		static const TSeed64 K[80] = {
		0x428a2f98d728ae22ull, 0x7137449123ef65cdull, 0xb5c0fbcfec4d3b2full, 0xe9b5dba58189dbbcull,
		0x3956c25bf348b538ull, 0x59f111f1b605d019ull, 0x923f82a4af194f9bull, 0xab1c5ed5da6d8118ull,
		0xd807aa98a3030242ull, 0x12835b0145706fbeull, 0x243185be4ee4b28cull, 0x550c7dc3d5ffb4e2ull,
		0x72be5d74f27b896full, 0x80deb1fe3b1696b1ull, 0x9bdc06a725c71235ull, 0xc19bf174cf692694ull,
		0xe49b69c19ef14ad2ull, 0xefbe4786384f25e3ull, 0x0fc19dc68b8cd5b5ull, 0x240ca1cc77ac9c65ull,
		0x2de92c6f592b0275ull, 0x4a7484aa6ea6e483ull, 0x5cb0a9dcbd41fbd4ull, 0x76f988da831153b5ull,
		0x983e5152ee66dfabull, 0xa831c66d2db43210ull, 0xb00327c898fb213full, 0xbf597fc7beef0ee4ull,
		0xc6e00bf33da88fc2ull, 0xd5a79147930aa725ull, 0x06ca6351e003826full, 0x142929670a0e6e70ull,
		0x27b70a8546d22ffcull, 0x2e1b21385c26c926ull, 0x4d2c6dfc5ac42aedull, 0x53380d139d95b3dfull,
		0x650a73548baf63deull, 0x766a0abb3c77b2a8ull, 0x81c2c92e47edaee6ull, 0x92722c851482353bull,
		0xa2bfe8a14cf10364ull, 0xa81a664bbc423001ull, 0xc24b8b70d0f89791ull, 0xc76c51a30654be30ull,
		0xd192e819d6ef5218ull, 0xd69906245565a910ull, 0xf40e35855771202aull, 0x106aa07032bbd1b8ull,
		0x19a4c116b8d2d0c8ull, 0x1e376c085141ab53ull, 0x2748774cdf8eeb99ull, 0x34b0bcb5e19b48a8ull,
		0x391c0cb3c5c95a63ull, 0x4ed8aa4ae3418acbull, 0x5b9cca4f7763e373ull, 0x682e6ff3d6b2b8a3ull,
		0x748f82ee5defb2fcull, 0x78a5636f43172f60ull, 0x84c87814a1f0ab72ull, 0x8cc702081a6439ecull,
		0x90befffa23631e28ull, 0xa4506cebde82bde9ull, 0xbef9a3f7b2c67915ull, 0xc67178f2e372532bull,
		0xca273eceea26619cull, 0xd186b8c721c0c207ull, 0xeada7dd6cde0eb1eull, 0xf57d4f7fee6ed178ull,
		0x06f067aa72176fbaull, 0x0a637dc5a2c898a6ull, 0x113f9804bef90daeull, 0x1b710b35131c471bull,
		0x28db77f523047d84ull, 0x32caab7b40c72493ull, 0x3c9ebe0a15c9bebcull, 0x431d67c49c100d4cull,
		0x4cc5d4becb3e42b6ull, 0x597f299cfc657e2aull, 0x5fcb6fab3ad6faecull, 0x6c44198c4a475817ull };
		TSeed64 w[80], s[8];
		for (int i = 0; i < 16; ++i)
			{
			w[i] = 0;
			for (int j = 0; j < 8; ++j) w[i] = w[i] << 8 | iBlock[i * 8 + j];
			}
		for (int i = 16; i < 80; ++i)
			w[i] = w[i - 16] + w[i - 7] + (Turn(w[i - 15], 1) ^ Turn(w[i - 15], 8) ^ w[i - 15] >> 7) + (Turn(w[i - 2], 19) ^ Turn(w[i - 2], 61) ^ w[i - 2] >> 6);
		for (int i = 0; i < 8; ++i) s[i] = iH[i];
		for (int i = 0; i < 80; ++i)
			{
			const TSeed64 a = s[7] + (Turn(s[4], 14) ^ Turn(s[4], 18) ^ Turn(s[4], 41)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + K[i] + w[i];
			const TSeed64 b = (Turn(s[0], 28) ^ Turn(s[0], 34) ^ Turn(s[0], 39)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
			for (int j = 7; j > 0; --j) s[j] = s[j - 1];
			s[4] += a;
			s[0] = a + b;
			}
		for (int i = 0; i < 8; ++i) iH[i] += s[i];
		}
	TSeed64 iH[8], iLength;
	TSeed8 iBlock[128];
	};

const int KSeedHash = 106;					// "$6$" + 16 + "$" + 86
const int KSeedPassword = 64;
const int KSeedSize = 0x10000;

// aSalt: 16 characters of ./0-9A-Za-z; aOut: KSeedHash characters and a zero
static void SeedHash(const TSeed8* aPassword, int aLength, const char* aSalt, char* aOut)
	{
	const int KSalt = 16;
	TSeed8 a[64], b[64], p[KSeedPassword], s[KSalt];
	if (aLength > KSeedPassword) aLength = KSeedPassword;
	TSha512 h;
	h.Add(aPassword, aLength); h.Add(aSalt, KSalt); h.Add(aPassword, aLength);
	h.End(b);
	h.Add(aPassword, aLength); h.Add(aSalt, KSalt);
	h.Add(b, aLength);						// (at most 64 bytes, see above)
	for (int n = aLength; n; n >>= 1) if (n & 1) h.Add(b, 64); else h.Add(aPassword, aLength);
	h.End(a);
	for (int i = 0; i < aLength; ++i) h.Add(aPassword, aLength);
	h.End(b);
	for (int i = 0; i < aLength; ++i) p[i] = b[i];
	for (int i = 0; i < 16 + a[0]; ++i) h.Add(aSalt, KSalt);
	h.End(b);
	for (int i = 0; i < KSalt; ++i) s[i] = b[i];
	for (int i = 0; i < 5000; ++i)
		{
		if (i & 1) h.Add(p, aLength); else h.Add(a, 64);
		if (i % 3) h.Add(s, KSalt);
		if (i % 7) h.Add(p, aLength);
		if (i & 1) h.Add(a, 64); else h.Add(p, aLength);
		h.End(a);
		}
	static const char KDigits[] = "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
	*aOut++ = '$'; *aOut++ = '6'; *aOut++ = '$';
	for (int i = 0; i < KSalt; ++i) *aOut++ = aSalt[i];
	*aOut++ = '$';
	for (int i = 0; i < 21; ++i)			// three bytes that lie 21 apart, in turning order
		{
		const int x = i, y = i + 21, z = i + 42;
		const int first = i % 3 == 0 ? x : i % 3 == 1 ? y : z, second = i % 3 == 0 ? y : i % 3 == 1 ? z : x, third = i % 3 == 0 ? z : i % 3 == 1 ? x : y;
		unsigned v = (unsigned)a[first] << 16 | (unsigned)a[second] << 8 | a[third];
		for (int j = 0; j < 4; ++j, v >>= 6) *aOut++ = KDigits[v & 63];
		}
	*aOut++ = KDigits[a[63] & 63]; *aOut++ = KDigits[a[63] >> 6];
	*aOut = 0;
	}

// a name that every system takes: a small letter first, then small letters, digits, - and _
static bool SeedUserValid(const char* aUser)
	{
	int n = 0;
	for (; aUser[n]; ++n)
		if (!((aUser[n] >= 'a' && aUser[n] <= 'z') || (n && ((aUser[n] >= '0' && aUser[n] <= '9') || aUser[n] == '-' || aUser[n] == '_')))) return false;
	return n > 0 && n <= 32;
	}

class TSeedText							// text that is cut rather than written too far
	{
public:
	TSeedText(TSeed8* aTo, int aMax) : iLength(0), iTo(aTo), iMax(aMax) {}
	TSeedText& operator<<(const char* aText) { while (*aText && iLength < iMax) iTo[iLength++] = (TSeed8)*aText++; return *this; }
	int iLength;
private:
	TSeed8* iTo;
	int iMax;
	};

static void SeedPut(TSeed8* aTo, unsigned aValue, int aBytes) { for (; aBytes; --aBytes, aValue >>= 8) *aTo++ = (TSeed8)aValue; }

// one file: a long name of at most 13 characters and its short one
static void SeedFile(TSeed8* aEntries, const char* aName, const char* aShort, int aCluster, int aLength)
	{
	static const TSeed8 KAt[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
	TSeed8 sum = 0;
	for (int i = 0; i < 11; ++i) sum = (TSeed8)((sum << 7 | sum >> 1) + (TSeed8)aShort[i]);
	aEntries[0] = 0x41; aEntries[11] = 0x0F; aEntries[13] = sum;
	bool over = false;
	for (int i = 0; i < 13; ++i)
		{
		SeedPut(aEntries + KAt[i], over ? 0xFFFF : (TSeed8)aName[i], 2);
		if (!over && !aName[i]) over = true;
		}
	TSeed8* e = aEntries + 32;
	for (int i = 0; i < 11; ++i) e[i] = (TSeed8)aShort[i];
	e[11] = 0x20;
	SeedPut(e + 16, 0x5C21, 2); SeedPut(e + 18, 0x5C21, 2); SeedPut(e + 24, 0x5C21, 2);		// 2026-01-01
	SeedPut(e + 26, aCluster, 2); SeedPut(e + 28, aLength, 4);
	}

// aDisk: KSeedSize bytes. aHash from SeedHash(), aId: a text of its own for each machine, aHost: the machine's name in the network
static void MakeSeed(TSeed8* aDisk, const char* aUser, const char* aHash, const char* aId, const char* aHost)
	{
	const int KSector = 512, KFats = KSector, KRoot = 3 * KSector, KData = 4 * KSector, KUserClusters = 8;
	for (int i = 0; i < KSeedSize; ++i) aDisk[i] = 0;
	static const char KJump[] = "\xEB\x3C\x90PHOREPOC";
	for (int i = 0; i < 11; ++i) aDisk[i] = (TSeed8)KJump[i];
	SeedPut(aDisk + 11, KSector, 2); aDisk[13] = 1; SeedPut(aDisk + 14, 1, 2); aDisk[16] = 2; SeedPut(aDisk + 17, 16, 2);
	SeedPut(aDisk + 19, KSeedSize / KSector, 2); aDisk[21] = 0xF8; SeedPut(aDisk + 22, 1, 2); SeedPut(aDisk + 24, 32, 2); SeedPut(aDisk + 26, 2, 2);
	aDisk[36] = 0x80; aDisk[38] = 0x29; SeedPut(aDisk + 39, 0x43494441, 4);
	static const char KLabel[] = "CIDATA     FAT12   ";
	for (int i = 0; i < 19; ++i) aDisk[43 + i] = (TSeed8)KLabel[i];
	aDisk[510] = 0x55; aDisk[511] = 0xAA;

	TSeedText user(aDisk + KData, KUserClusters * KSector);
	user << "#cloud-config\nusers:\n  - name: " << aUser << "\n    lock_passwd: false\n    hashed_passwd: \"" << aHash
		<< "\"\n    sudo: \"ALL=(ALL) NOPASSWD:ALL\"\n    doas:\n      - \"permit nopass " << aUser
		<< "\"\nssh_pwauth: true\nruncmd:\n  - \"test ! -x /bin/bash || usermod -s /bin/bash " << aUser << "\"\n";
	TSeedText meta(aDisk + KData + KUserClusters * KSector, KSector);
	meta << "instance-id: " << aId << "\nlocal-hostname: " << aHost << "\n";

	for (int i = 0; i < 11; ++i) aDisk[KRoot + i] = (TSeed8)KLabel[i];
	aDisk[KRoot + 11] = 0x08;
	SeedPut(aDisk + KRoot + 24, 0x5C21, 2);
	SeedFile(aDisk + KRoot + 32, "user-data", "USER-D~1   ", 2, user.iLength);
	SeedFile(aDisk + KRoot + 96, "meta-data", "META-D~1   ", 2 + KUserClusters, meta.iLength);

	unsigned next[2 + KUserClusters + 1];
	const int used = (user.iLength + KSector - 1) / KSector;
	for (int i = 0; i < 2 + KUserClusters + 1; ++i) next[i] = 0;
	next[0] = 0xFF8; next[1] = 0xFFF; next[2 + KUserClusters] = 0xFFF;
	for (int i = 0; i < used; ++i) next[2 + i] = i + 1 < used ? 3 + i : 0xFFF;
	for (int f = 0; f < 2; ++f)
		{
		TSeed8* fat = aDisk + KFats + f * KSector;
		for (int i = 0; i < 2 + KUserClusters + 1; ++i)
			{
			TSeed8* e = fat + i * 3 / 2;
			if (i & 1) { e[0] = (TSeed8)(e[0] | next[i] << 4); e[1] = (TSeed8)(next[i] >> 4); }
			else { e[0] = (TSeed8)next[i]; e[1] = (TSeed8)(next[i] >> 8); }
			}
		}
	}

#endif
