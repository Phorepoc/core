// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phegpulayers.cpp -- OURS (2026-12-11, GPU plan step (d): multi-layer composition scenes). KLayers overlapping child
// windows, each with its OWN EGL window surface: under NGA every such surface is a separate composition element, so the
// composer has KLayers surface layers + the UI layer to put together each frame (glestri gives it one). The last layer
// is translucent (an alpha config + the window's alpha channel): the composer has to BLEND it, not just pick the top
// opaque layer. One GLES2 context is made current on each surface in turn; each layer draws its own rotating triangle
// on its own background and swaps. "[phegpulayers] N layers: F frames in T ms" every ~2 s in the log (F = full scene
// rounds, every layer swapped once per round).
#include <e32std.h>
#include <e32base.h>
#include <e32debug.h>
#include <w32std.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <math.h>

const TInt KMaxLayers = 8;
static TInt KLayers = 4;		// the command line: "<layers 1-8> [o]" -- o = every layer opaque (no translucent one)
static TBool Translucent = ETrue;

static const char KVs[] =
	"attribute vec2 aPos;\n"
	"attribute vec3 aCol;\n"
	"uniform float uAngle;\n"
	"varying vec3 vCol;\n"
	"void main() {\n"
	"  float c = cos(uAngle), s = sin(uAngle);\n"
	"  gl_Position = vec4(c * aPos.x - s * aPos.y, s * aPos.x + c * aPos.y, 0.0, 1.0);\n"
	"  vCol = aCol;\n"
	"}\n";
static const char KFs[] =
	"precision mediump float;\n"
	"varying vec3 vCol;\n"
	"uniform float uAlpha;\n"
	"void main() { gl_FragColor = vec4(vCol, uAlpha); }\n";

static GLuint Compile(GLenum aType, const char* aSrc)
	{
	GLuint s = glCreateShader(aType);
	glShaderSource(s, 1, &aSrc, NULL);
	glCompileShader(s);
	GLint ok = 0;
	glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok)
		{
		char log[256];
		glGetShaderInfoLog(s, sizeof(log), NULL, log);
		RDebug::Printf("[phegpulayers] shader compile failed: %s", log);
		}
	return s;
	}

static EGLConfig ChooseConfig(EGLDisplay aDpy, TInt aAlpha)
	{
	const EGLint attr[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
		EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, aAlpha, EGL_NONE };
	EGLConfig cfg = 0;
	EGLint n = 0;
	if (!eglChooseConfig(aDpy, attr, &cfg, 1, &n) || n < 1)
		{
		RDebug::Printf("[phegpulayers] eglChooseConfig(alpha %d) failed 0x%x n=%d", aAlpha, eglGetError(), n);
		User::Leave(KErrNotSupported);
		}
	return cfg;
	}

static void MainL()
	{
	TBuf<32> cmd;
	if (User::CommandLineLength() <= cmd.MaxLength())
		User::CommandLine(cmd);
	TLex lex(cmd);
	TInt n = 0;
	if (lex.Val(n) == KErrNone && n >= 1 && n <= KMaxLayers)
		KLayers = n;
	lex.SkipSpace();
	if (lex.Get() == 'o')
		Translucent = EFalse;
	RDebug::Printf("[phegpulayers] %d layers, %s", KLayers, Translucent ? "the last translucent" : "all opaque");
	RWsSession ws;
	User::LeaveIfError(ws.Connect());
	CleanupClosePushL(ws);
	CWsScreenDevice* screen = new (ELeave) CWsScreenDevice(ws);
	CleanupStack::PushL(screen);
	User::LeaveIfError(screen->Construct());
	RWindowGroup group(ws);
	User::LeaveIfError(group.Construct(0x47504c31, ETrue));
	CleanupClosePushL(group);
	const TSize scr = screen->SizeInPixels();

	// the layers: a 2x2 grid of windows 60% of the screen each, overlapping in the middle; the last one translucent
	RWindow win[KMaxLayers];
	TSize size[KMaxLayers];
	for (TInt i = 0; i < KLayers; ++i)
		{
		win[i] = RWindow(ws);
		User::LeaveIfError(win[i].Construct(group, 0x47504c40 + i));
		size[i] = TSize(scr.iWidth * 6 / 10, scr.iHeight * 6 / 10);
		const TPoint pos((i & 1) ? scr.iWidth - size[i].iWidth : 0, (i & 2) ? scr.iHeight - size[i].iHeight : 0);
		win[i].SetExtent(pos, size[i]);
		if (Translucent && i == KLayers - 1)
			{
			const TInt r = win[i].SetTransparencyAlphaChannel();
			win[i].SetSurfaceTransparency(ETrue);	// the GL surface is blended by its own alpha (cliwin_nga.cpp)
			RDebug::Printf("[phegpulayers] layer %d translucent: SetTransparencyAlphaChannel %d + SetSurfaceTransparency", i, r);
			}
		win[i].Activate();
		}
	group.SetOrdinalPosition(0, 1000);		// in front of the launcher (the always-at-front priority)
	ws.Flush();

	EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	EGLint major = 0, minor = 0;
	if (!eglInitialize(dpy, &major, &minor))
		{
		RDebug::Printf("[phegpulayers] eglInitialize failed 0x%x", eglGetError());
		User::Leave(KErrNotSupported);
		}
	const EGLConfig opaque = ChooseConfig(dpy, 0);
	const EGLConfig translucent = ChooseConfig(dpy, 8);
	EGLSurface surf[KMaxLayers];
	for (TInt i = 0; i < KLayers; ++i)
		{
		surf[i] = eglCreateWindowSurface(dpy, (Translucent && i == KLayers - 1) ? translucent : opaque, (EGLNativeWindowType)&win[i], NULL);
		if (surf[i] == EGL_NO_SURFACE)
			{
			RDebug::Printf("[phegpulayers] eglCreateWindowSurface(layer %d) failed 0x%x", i, eglGetError());
			User::Leave(KErrGeneral);
			}
		}
	// one context per config: a context is only made current on surfaces of a compatible config
	const EGLint ctxAttr[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	eglBindAPI(EGL_OPENGL_ES_API);
	EGLContext ctx[2];
	ctx[0] = eglCreateContext(dpy, opaque, EGL_NO_CONTEXT, ctxAttr);
	ctx[1] = eglCreateContext(dpy, translucent, EGL_NO_CONTEXT, ctxAttr);
	if (ctx[0] == EGL_NO_CONTEXT || ctx[1] == EGL_NO_CONTEXT)
		{
		RDebug::Printf("[phegpulayers] eglCreateContext failed 0x%x", eglGetError());
		User::Leave(KErrGeneral);
		}
	GLint uAngle[2], uAlpha[2];
	for (TInt c = 0; c < 2; ++c)
		{
		if ((c == 1 && !Translucent) || (c == 0 && Translucent && KLayers == 1))
			continue;						// no surface of this context's config
		if (!eglMakeCurrent(dpy, surf[c ? KLayers - 1 : 0], surf[c ? KLayers - 1 : 0], ctx[c]))
			{
			RDebug::Printf("[phegpulayers] eglMakeCurrent failed 0x%x", eglGetError());
			User::Leave(KErrGeneral);
			}
		GLuint prog = glCreateProgram();
		glAttachShader(prog, Compile(GL_VERTEX_SHADER, KVs));
		glAttachShader(prog, Compile(GL_FRAGMENT_SHADER, KFs));
		glBindAttribLocation(prog, 0, "aPos");
		glBindAttribLocation(prog, 1, "aCol");
		glLinkProgram(prog);
		GLint linked = 0;
		glGetProgramiv(prog, GL_LINK_STATUS, &linked);
		glUseProgram(prog);
		uAngle[c] = glGetUniformLocation(prog, "uAngle");
		uAlpha[c] = glGetUniformLocation(prog, "uAlpha");
		static const GLfloat KPos[] = { 0.0f, 0.8f, -0.7f, -0.45f, 0.7f, -0.45f };
		static const GLfloat KCol[] = { 1.0f, 0.2f, 0.2f, 0.2f, 1.0f, 0.2f, 0.2f, 0.4f, 1.0f };
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, KPos);
		glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, KCol);
		glEnableVertexAttribArray(0);
		glEnableVertexAttribArray(1);
		if (c == 0)
			RDebug::Printf("[phegpulayers] GL_RENDERER '%s', program linked=%d, %d layers %dx%d", glGetString(GL_RENDERER),
							linked, KLayers, size[0].iWidth, size[0].iHeight);
		}

	TUint32 t0 = User::NTickCount();
	TInt rounds = 0;
	for (TInt f = 0; ; ++f)
		{
		for (TInt i = 0; i < KLayers; ++i)
			{
			const TInt c = (Translucent && i == KLayers - 1) ? 1 : 0;
			eglMakeCurrent(dpy, surf[i], surf[i], ctx[c]);
			glViewport(0, 0, size[i].iWidth, size[i].iHeight);
			const float t = f * 0.03f + i * 1.57f;
			if (c)		// the translucent layer: a half-transparent tint, its triangle opaque
				glClearColor(0.5f, 0.5f, 0.1f, 0.5f);
			else
				glClearColor(0.10f + 0.2f * (i == 0), 0.12f + 0.2f * (i == 1), 0.20f + 0.2f * (i == 2), 1.0f);
			glClear(GL_COLOR_BUFFER_BIT);
			glUniform1f(uAngle[c], (i & 1) ? -t : t);
			glUniform1f(uAlpha[c], 1.0f);
			glDrawArrays(GL_TRIANGLES, 0, 3);
			eglSwapBuffers(dpy, surf[i]);
			}
		++rounds;
		const TUint32 now = User::NTickCount();
		if (now - t0 >= 2000)
			{
			RDebug::Printf("[phegpulayers] %d layers: %d frames in %u ms (glGetError 0x%x)", KLayers, rounds, now - t0,
							glGetError());
			rounds = 0;
			t0 = now;
			}
		User::After(0);   // let the window server and other threads in
		}
	}

GLDEF_C TInt E32Main()
	{
	CTrapCleanup* cleanup = CTrapCleanup::New();
	RDebug::Printf("[phegpulayers] start");
	TRAPD(err, MainL());
	RDebug::Printf("[phegpulayers] exit err=%d", err);
	delete cleanup;
	return err;
	}
