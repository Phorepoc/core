// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// shim.h -- the few Symbian types pheltsy_at.h needs in the host tests
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

typedef int TInt;
typedef unsigned int TUint;
typedef int TBool;
typedef unsigned char TUint8;
typedef char16_t TText;
enum { EFalse = 0, ETrue = 1 };
enum { KErrNone = 0, KErrArgument = -6, KErrInUse = -14, KErrNotReady = -18 };
enum TRadix { EDecimal = 10, EHex = 16 };
static inline TInt Min(TInt a, TInt b) { return a < b ? a : b; }
static inline TInt Max(TInt a, TInt b) { return a > b ? a : b; }

static void Panic(const char* aWhat) { printf("PANIC %s\n", aWhat); exit(3); }

// descriptors that stop the test where the real ones would panic
template <class C> class TDesT
	{
public:
	TDesT() : iP(0), iN(0) {}
	TDesT(const C* p, TInt n) : iP(p), iN(n) {}
	TInt Length() const { return iN; }
	const C* Ptr() const { return iP; }
	C operator[](TInt i) const { if (i < 0 || i >= iN) Panic("index"); return iP[i]; }
	TInt Locate(TInt c) const { for (TInt i = 0; i < iN; ++i) if ((TInt)iP[i] == c) return i; return -1; }
	TInt Find(const TDesT& o) const { for (TInt i = 0; i + o.iN <= iN; ++i) if (TDesT(iP + i, o.iN).Compare(o) == 0) return i; return -1; }
	TInt Compare(const TDesT& o) const { for (TInt i = 0; i < Min(iN, o.iN); ++i) if (iP[i] != o.iP[i]) return iP[i] < o.iP[i] ? -1 : 1; return iN - o.iN; }
	TInt LocateReverse(TInt c) const { for (TInt i = iN - 1; i >= 0; --i) if ((TInt)iP[i] == c) return i; return -1; }
	TDesT Mid(TInt a) const { if (a < 0 || a > iN) Panic("Mid"); return TDesT(iP + a, iN - a); }
	TDesT Mid(TInt a, TInt n) const { if (a < 0 || n < 0 || a + n > iN) Panic("Mid"); return TDesT(iP + a, n); }
	TDesT Left(TInt n) const { if (n < 0) Panic("Left"); return TDesT(iP, Min(n, iN)); }
	TDesT Right(TInt n) const { if (n < 0) Panic("Right"); n = Min(n, iN); return TDesT(iP + iN - n, n); }
	bool operator==(const TDesT& o) const { return Compare(o) == 0; }
protected:
	const C* iP;
	TInt iN;
	};
typedef TDesT<char> TDesC8;
typedef TDesT<char16_t> TDesC;
class TPtrC : public TDesC
	{
public:
	TPtrC() {}
	TPtrC(const TDesC& d) : TDesC(d) {}
	};
class TPtrC8 : public TDesC8
	{
public:
	TPtrC8() {}
	TPtrC8(const TDesC8& d) : TDesC8(d) {}
	TPtrC8(const TUint8* p, TInt n) : TDesC8((const char*)p, n) {}
	void Set(const TDesC8& d) { iP = d.Ptr(); iN = d.Length(); }
	};
#define _L8(s) TDesC8(s, (TInt)sizeof(s) - 1)
#define _L(s) TDesC(u##s, (TInt)(sizeof(u##s) / 2) - 1)

template <class C> class TDesMod : public TDesT<C>
	{
public:
	TDesMod(C* aBuf, TInt aMax) : TDesT<C>(aBuf, 0), iBuf(aBuf), iMax(aMax) {}
	TInt MaxLength() const { return iMax; }
	using TDesT<C>::operator[];
	C& operator[](TInt i) { if (i < 0 || i >= this->iN) Panic("index"); return iBuf[i]; }
	void Zero() { this->iN = 0; }
	void FillZ() { for (TInt i = 0; i < iMax; ++i) iBuf[i] = 0; }
	void SetLength(TInt n) { if (n < 0 || n > iMax) Panic("SetLength"); this->iN = n; }
	void Append(TInt c) { if (this->iN >= iMax) Panic("Append"); iBuf[this->iN++] = (C)c; }
	template <class D> void Copy(const TDesT<D>& d) { Zero(); if (d.Length() > iMax) Panic("Copy"); for (TInt i = 0; i < d.Length(); ++i) Append(d[i]); }
	void Append(const TDesT<C>& d) { for (TInt i = 0; i < d.Length(); ++i) Append((TInt)d[i]); }
	void AppendNumFixedWidthUC(TUint v, TRadix r, TInt w) { char b[16]; sprintf(b, r == EHex ? "%0*X" : "%0*u", w, v); for (char* p = b; *p; ++p) Append(*p); }
	void AppendNum(TInt v) { char b[16]; sprintf(b, "%d", v); for (char* p = b; *p; ++p) Append(*p); }
	void Insert(TInt aAt, const TDesT<C>& d)
		{
		if (this->iN + d.Length() > iMax) Panic("Insert");
		for (TInt i = this->iN - 1; i >= aAt; --i) iBuf[i + d.Length()] = iBuf[i];
		for (TInt i = 0; i < d.Length(); ++i) iBuf[aAt + i] = d[i];
		this->iN += d.Length();
		}
private:
	C* iBuf;
	TInt iMax;
	};
typedef TDesMod<char16_t> TDes;
typedef TDesMod<char> TDes8;
template <class C, TInt N> class TBufT : public TDesMod<C>
	{
public:
	TBufT() : TDesMod<C>(iData, N) {}
	TBufT(const TDesT<C>& d) : TDesMod<C>(iData, N) { this->Copy(d); }
	TBufT(const TBufT& o) : TDesMod<C>(iData, N) { this->Copy(o); }
	TBufT& operator=(const TBufT& o) { this->Copy(o); return *this; }
private:
	C iData[N];
	};
template <TInt N> using TBuf8 = TBufT<char, N>;
template <TInt N> using TBuf = TBufT<char16_t, N>;

class TLex8
	{
public:
	TLex8(const TDesC8& d) : iD(d) {}
	TInt Val(TUint& v, TRadix r) const
		{
		TInt i = 0;
		v = 0;
		for (; i < iD.Length(); ++i)
			{
			const char c = iD[i];
			const TInt n = c >= '0' && c <= '9' ? c - '0' : r == EHex && c >= 'A' && c <= 'F' ? c - 'A' + 10 : r == EHex && c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
			if (n < 0)
				break;
			v = v * r + n;
			}
		return i ? 0 : -1;
		}
private:
	TDesC8 iD;
	};
template <class T> class RArray
	{
public:
	TInt Append(const T& t) { iV.push_back(t); return 0; }
	TInt Count() const { return (TInt)iV.size(); }
	const T& operator[](TInt i) const { return iV.at(i); }
	T& operator[](TInt i) { return iV.at(i); }
	void Reset() { iV.clear(); }
private:
	std::vector<T> iV;
	};
static std::string gLog;
struct RDebug
	{
	static void Printf(const char* f, ...) { char b[256]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); gLog += b; gLog += "\n"; }
	};
