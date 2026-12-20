#include "Display.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <vector>

#include <windows.h>
#include <objidl.h>
namespace Gdiplus { using std::max; using std::min; }
#include <gdiplus.h>

using Gdiplus::Color;
using Gdiplus::Graphics;
using Gdiplus::PointF;
using Gdiplus::RectF;


//Layout
//everything is drawn on a fixed canvas and scaled to the window
static const float CanvasWidth = 1100.0f;
static const float CanvasHeight = 680.0f;

static const int HistoryCount = 480;	//points in the scrolling lines (about 8 seconds)
static const int ScopeCount = 1024;


//Colors
static const Color BackgroundColor(255, 16, 18, 24);
static const Color PanelColor(255, 30, 34, 44);
static const Color TextColor(255, 232, 234, 240);
static const Color DimColor(255, 132, 140, 158);
static const Color GameColor(255, 110, 168, 255);
static const Color CalmColor(255, 95, 211, 166);
static const Color ChaseColor(255, 255, 107, 107);
static const Color AudioColor(255, 255, 209, 102);
static const Color GoodColor(255, 95, 211, 166);
static const Color BadColor(255, 255, 90, 90);


//Keys
struct KeyInfo
{
	wchar_t Letter;
	const wchar_t* Label;
	EInputEvent Event;
};

static const KeyInfo Keys[4] =
{
	{L'W', L"kick", EInputEvent::Kick},
	{L'E', L"snare", EInputEvent::Snare},
	{L'R', L"viral", EInputEvent::EnemySpotted},
	{L'T', L"safe zone", EInputEvent::EnemyDead},
};


struct DisplayState
{
	SharedChannels* Channels = nullptr;
	SharedStats* Stats = nullptr;

	//Time + Keys
	std::chrono::steady_clock::time_point StartTime = std::chrono::steady_clock::now();
	double LastUpdate = 0.0;
	double KeyPressedAt[4] = {-10.0, -10.0, -10.0, -10.0};
	bool bOverloadHeld = false;

	//Scrolling lines (written at Head)
	float GameLine[HistoryCount] = {};
	float CalmLine[HistoryCount] = {};
	float ChaseLine[HistoryCount] = {};
	int Head = 0;

	//Sound wave
	float Scope[ScopeCount] = {};
	int ScopeHead = 0;

	//Remembered from the last update
	uint64_t LastSent = 0;
	uint64_t LastRead[TrackCount] = {};
	float GameHold = 0.0f;
	float ReadRate[TrackCount] = {};
	float MailboxPeak = 0.0f;

	//Messages per second (measured over half second windows)
	double RateWindowStart = 0.0;
	uint64_t RateWindowSent = 0;
	double MessagesPerSecond = 0.0;
};

static double GetSecondsSinceStart(const DisplayState& State)
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - State.StartTime).count();
}


//Update
static void Update(DisplayState& State)
{
	//reads the shared numbers and adds one point to every line

	SharedStats& Stats = *State.Stats;

	double Now = GetSecondsSinceStart(State);
	double Elapsed = std::max(0.001, Now - State.LastUpdate);
	State.LastUpdate = Now;


	//Game Thread
	//messages sent since the last update. logarithmic, so 1 message and 2000 are both visible
	uint64_t Sent = Stats.MessagesSent;
	uint64_t SentNow = Sent - State.LastSent;
	State.LastSent = Sent;

	float Spike = 0.0f;
	if (SentNow > 0) Spike = std::min(1.0f, 0.2f + 0.8f * std::log10(1.0f + (float)SentNow) / std::log10(4001.0f));

	State.GameHold = std::max(Spike, State.GameHold * 0.85f);
	State.GameLine[State.Head] = State.GameHold;

	if (Now - State.RateWindowStart >= 0.5)
	{
		State.MessagesPerSecond = (double)(Sent - State.RateWindowSent) / (Now - State.RateWindowStart);
		State.RateWindowStart = Now;
		State.RateWindowSent = Sent;
	}


	//Music Stream Thread
	//how fast each file is being read. 1 = exactly as fast as it is being played
	float* Lines[TrackCount] = {State.CalmLine, State.ChaseLine};

	for (int Track = 0; Track < TrackCount; Track++)
	{
		uint64_t Read = Stats.FramesRead[Track];
		float Rate = (float)((double)(Read - State.LastRead[Track]) / (Elapsed * SampleRate));
		State.LastRead[Track] = Read;

		State.ReadRate[Track] = State.ReadRate[Track] * 0.9f + Rate * 0.1f;
		Lines[Track][State.Head] = std::min(1.0f, State.ReadRate[Track] / 1.6f);
	}

	State.Head = (State.Head + 1) % HistoryCount;


	//Audio Thread
	//the newest piece of the sound wave it produced
	float Points[2048];
	size_t Received = State.Channels->Scope.PopMany(Points, 2048);

	for (size_t i = 0; i < Received; i++)
	{
		State.Scope[State.ScopeHead] = Points[i];
		State.ScopeHead = (State.ScopeHead + 1) % ScopeCount;
	}

	float Waiting = (float)State.Channels->AudioMessages.GetSizeApprox();
	State.MailboxPeak = std::max(Waiting, State.MailboxPeak * 0.9f);
}


//Drawing --> Helpers
static void DrawLabel(Graphics& G, const wchar_t* Text, float X, float Y, float Size, bool bBold, const Color& InColor,
	Gdiplus::StringAlignment Alignment = Gdiplus::StringAlignmentNear)
{
	Gdiplus::FontFamily Family(L"Segoe UI");
	Gdiplus::Font Font(&Family, Size, bBold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
	Gdiplus::SolidBrush Brush(InColor);
	Gdiplus::StringFormat Format;
	Format.SetAlignment(Alignment);

	G.DrawString(Text, -1, &Font, PointF(X, Y), &Format, &Brush);
}

static void DrawHistory(Graphics& G, const float* Values, int Head, const RectF& Area, const Color& LineColor)
{
	//scrolling line. values are 0 to 1, oldest on the left

	std::vector<PointF> Points(HistoryCount);

	for (int i = 0; i < HistoryCount; i++)
	{
		float Value = Values[(Head + i) % HistoryCount];

		Points[i].X = Area.X + Area.Width * (float)i / (float)(HistoryCount - 1);
		Points[i].Y = Area.GetBottom() - 2.0f - Value * (Area.Height - 6.0f);
	}

	Gdiplus::Pen Pen(LineColor, 2.5f);
	Pen.SetLineJoin(Gdiplus::LineJoinRound);
	G.DrawLines(&Pen, Points.data(), HistoryCount);
}

static void DrawScope(Graphics& G, const DisplayState& State, const RectF& Area, const Color& LineColor)
{
	std::vector<PointF> Points(ScopeCount);
	float Middle = Area.Y + Area.Height * 0.5f;

	for (int i = 0; i < ScopeCount; i++)
	{
		float Value = std::clamp(State.Scope[(State.ScopeHead + i) % ScopeCount] * 1.6f, -1.0f, 1.0f);

		Points[i].X = Area.X + Area.Width * (float)i / (float)(ScopeCount - 1);
		Points[i].Y = Middle - Value * (Area.Height * 0.5f - 3.0f);
	}

	Gdiplus::Pen Pen(LineColor, 2.0f);
	Pen.SetLineJoin(Gdiplus::LineJoinRound);
	G.DrawLines(&Pen, Points.data(), ScopeCount);
}

static void DrawGraphBackground(Graphics& G, const RectF& Area)
{
	Gdiplus::SolidBrush Fill(PanelColor);
	G.FillRectangle(&Fill, Area);
}

static Color BlendColors(const Color& From, const Color& To, float Amount)
{
	Amount = std::clamp(Amount, 0.0f, 1.0f);

	BYTE R = (BYTE)(From.GetR() + (To.GetR() - From.GetR()) * Amount);
	BYTE G = (BYTE)(From.GetG() + (To.GetG() - From.GetG()) * Amount);
	BYTE B = (BYTE)(From.GetB() + (To.GetB() - From.GetB()) * Amount);

	return Color(255, R, G, B);
}


//Drawing
static void Draw(Graphics& G, const DisplayState& State)
{
	SharedStats& Stats = *State.Stats;
	SharedChannels& Channels = *State.Channels;

	double Now = GetSecondsSinceStart(State);
	wchar_t Text[160];


	//The four keys, each with its label above
	const float KeyCentres[4] = {250.0f, 450.0f, 650.0f, 850.0f};

	for (int i = 0; i < 4; i++)
	{
		float Flash = 1.0f - (float)((Now - State.KeyPressedAt[i]) / 0.35);
		RectF Box(KeyCentres[i] - 42.0f, 78.0f, 84.0f, 84.0f);

		Gdiplus::SolidBrush Fill(BlendColors(PanelColor, GameColor, Flash));
		G.FillRectangle(&Fill, Box);

		Gdiplus::Pen Border(GameColor, 2.5f);
		G.DrawRectangle(&Border, Box);

		const wchar_t Letter[2] = {Keys[i].Letter, 0};
		DrawLabel(G, Keys[i].Label, KeyCentres[i], 44.0f, 18.0f, false, TextColor, Gdiplus::StringAlignmentCenter);
		DrawLabel(G, Letter, KeyCentres[i], 96.0f, 38.0f, true, TextColor, Gdiplus::StringAlignmentCenter);
	}


	//One row per thread
	const float LabelX = 56.0f;
	const float GraphX = 350.0f;
	const float GraphWidth = 694.0f;
	const float GraphHeight = 84.0f;
	const float RowTop[3] = {232.0f, 350.0f, 468.0f};


	//Row --> Game Thread
	{
		RectF Area(GraphX, RowTop[0], GraphWidth, GraphHeight);
		DrawGraphBackground(G, Area);
		DrawHistory(G, State.GameLine, State.Head, Area, GameColor);

		DrawLabel(G, L"Game thread", LabelX, RowTop[0] - 4.0f, 24.0f, true, GameColor);

		swprintf(Text, 160, L"messages sent: %llu", Stats.MessagesSent.load());
		DrawLabel(G, Text, LabelX, RowTop[0] + 30.0f, 15.0f, false, DimColor);

		int Capacity = (int)Channels.AudioMessages.GetCapacity();
		swprintf(Text, 160, L"mailbox: %d / %d", (int)(State.MailboxPeak + 0.5f), Capacity);
		DrawLabel(G, Text, LabelX, RowTop[0] + 50.0f, 15.0f, false, DimColor);

		//mailbox bar
		RectF Bar(LabelX + 150.0f, RowTop[0] + 56.0f, 110.0f, 9.0f);
		float FillAmount = std::min(1.0f, State.MailboxPeak / (float)Capacity);

		Gdiplus::SolidBrush BarBack(PanelColor);
		Gdiplus::SolidBrush BarFill(GameColor);
		G.FillRectangle(&BarBack, Bar);
		G.FillRectangle(&BarFill, RectF(Bar.X, Bar.Y, Bar.Width * FillAmount, Bar.Height));

		uint64_t Skipped = Stats.UpdatesSkipped;
		if (Skipped > 0)
		{
			swprintf(Text, 160, L"position updates skipped: %llu", Skipped);
			DrawLabel(G, Text, LabelX, RowTop[0] + 70.0f, 15.0f, false, DimColor);
		}
	}


	//Row --> Music Stream Thread
	{
		RectF Area(GraphX, RowTop[1], GraphWidth, GraphHeight);
		DrawGraphBackground(G, Area);
		DrawHistory(G, State.CalmLine, State.Head, Area, CalmColor);
		DrawHistory(G, State.ChaseLine, State.Head, Area, ChaseColor);

		DrawLabel(G, L"Music stream thread", LabelX, RowTop[1] - 4.0f, 24.0f, true, TextColor);

		const wchar_t* Names[TrackCount] = {L"calm", L"chase"};
		const Color Colors[TrackCount] = {CalmColor, ChaseColor};

		for (int Track = 0; Track < TrackCount; Track++)
		{
			Mailbox<float>& Music = Channels.GetMusic(Track);
			int Ready = (int)(100.0 * (double)Music.GetSizeApprox() / (double)Music.GetCapacity() + 0.5);
			const wchar_t* Status = State.ReadRate[Track] > 0.05f ? L"reading" : L"resting";

			swprintf(Text, 160, L"%ls file: %ls, %d%% ready", Names[Track], Status, Ready);
			DrawLabel(G, Text, LabelX, RowTop[1] + 30.0f + 20.0f * Track, 15.0f, false, Colors[Track]);
		}
	}


	//Row --> Audio Thread
	{
		RectF Area(GraphX, RowTop[2], GraphWidth, GraphHeight);
		DrawGraphBackground(G, Area);
		DrawScope(G, State, Area, AudioColor);

		DrawLabel(G, L"Audio thread", LabelX, RowTop[2] - 4.0f, 24.0f, true, AudioColor);

		swprintf(Text, 160, L"sounds playing: %d", Stats.SoundsPlaying.load());
		DrawLabel(G, Text, LabelX, RowTop[2] + 30.0f, 15.0f, false, DimColor);

		swprintf(Text, 160, L"time limit used: %.1f%%", 100.0f * Stats.TimeUsed);
		DrawLabel(G, Text, LabelX, RowTop[2] + 50.0f, 15.0f, false, DimColor);

		int CalmPercent = (int)(100.0f * Stats.MusicGain[TrackCalm] + 0.5f);
		int ChasePercent = (int)(100.0f * Stats.MusicGain[TrackChase] + 0.5f);
		swprintf(Text, 160, L"music: calm %d%%, chase %d%%", CalmPercent, ChasePercent);
		DrawLabel(G, Text, LabelX, RowTop[2] + 70.0f, 15.0f, false, DimColor);
	}


	//Glitch counter
	uint64_t Glitches = Stats.LateMusic + Stats.OverTimeLimit;

	swprintf(Text, 160, L"Glitches: %llu", Glitches);
	DrawLabel(G, Text, LabelX, 598.0f, 30.0f, true, Glitches == 0 ? GoodColor : BadColor);


	//Overload
	if (Stats.bOverload)
	{
		swprintf(Text, 160, L"OVERLOADING: %.0f messages per second", State.MessagesPerSecond);
		DrawLabel(G, Text, GraphX + GraphWidth, 606.0f, 20.0f, true, BadColor, Gdiplus::StringAlignmentFar);
	}
	else
	{
		DrawLabel(G, L"hold O to overload", GraphX + GraphWidth, 606.0f, 20.0f, false, DimColor, Gdiplus::StringAlignmentFar);
	}
}

static void Paint(HWND Window, const DisplayState& State)
{
	PAINTSTRUCT PaintInfo;
	HDC Screen = BeginPaint(Window, &PaintInfo);

	RECT Client;
	GetClientRect(Window, &Client);
	int Width = Client.right - Client.left;
	int Height = Client.bottom - Client.top;

	if (Width > 0 && Height > 0)
	{
		//draw into a hidden picture first, then show it in one go --> no flicker
		Gdiplus::Bitmap Picture(Width, Height, PixelFormat32bppPARGB);
		{
			Graphics G(&Picture);
			G.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
			G.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
			G.Clear(BackgroundColor);

			float Scale = std::min(Width / CanvasWidth, Height / CanvasHeight);
			G.TranslateTransform((Width - CanvasWidth * Scale) * 0.5f, (Height - CanvasHeight * Scale) * 0.5f);
			G.ScaleTransform(Scale, Scale);

			Draw(G, State);
		}

		Graphics Target(Screen);
		Target.DrawImage(&Picture, 0, 0);
	}

	EndPaint(Window, &PaintInfo);
}


//Input
static void SetOverload(DisplayState& State, bool bOn)
{
	if (State.bOverloadHeld == bOn) return;

	State.bOverloadHeld = bOn;
	State.Channels->Input.Push(bOn ? EInputEvent::OverloadOn : EInputEvent::OverloadOff);
}

static void OnKeyDown(HWND Window, DisplayState& State, WPARAM Key, bool bIsRepeat)
{
	if (Key == VK_ESCAPE)
	{
		DestroyWindow(Window);
		return;
	}

	if (bIsRepeat) return;	//key is being held down

	if (Key == 'O')
	{
		SetOverload(State, true);
		return;
	}

	for (int i = 0; i < 4; i++)
	{
		if (Key != (WPARAM)Keys[i].Letter) continue;

		//the window thread is the only producer of this mailbox
		State.Channels->Input.Push(Keys[i].Event);
		State.KeyPressedAt[i] = GetSecondsSinceStart(State);
	}
}


//Window
static LRESULT CALLBACK WindowProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	if (Message == WM_CREATE)
	{
		CREATESTRUCTW* Create = (CREATESTRUCTW*)LParam;
		SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Create->lpCreateParams);
		SetTimer(Window, 1, 16, nullptr);
		return 0;
	}

	DisplayState* State = (DisplayState*)GetWindowLongPtrW(Window, GWLP_USERDATA);
	if (!State) return DefWindowProcW(Window, Message, WParam, LParam);

	switch (Message)
	{
		case WM_KEYDOWN:
			OnKeyDown(Window, *State, WParam, (LParam & (1 << 30)) != 0);
			return 0;

		case WM_KEYUP:
			if (WParam == 'O') SetOverload(*State, false);
			return 0;

		case WM_KILLFOCUS:
			SetOverload(*State, false);
			return 0;

		case WM_TIMER:
			Update(*State);
			InvalidateRect(Window, nullptr, FALSE);
			return 0;

		case WM_ERASEBKGND:
			return 1;	//everything is repainted anyway

		case WM_PAINT:
			Paint(Window, *State);
			return 0;

		case WM_DESTROY:
			KillTimer(Window, 1);
			PostQuitMessage(0);
			return 0;
	}

	return DefWindowProcW(Window, Message, WParam, LParam);
}

int RunDisplay(HINSTANCE__* Instance, SharedChannels& Channels, SharedStats& Stats)
{
	Gdiplus::GdiplusStartupInput StartupInput;
	ULONG_PTR DrawingToken = 0;
	Gdiplus::GdiplusStartup(&DrawingToken, &StartupInput, nullptr);

	DisplayState State;
	State.Channels = &Channels;
	State.Stats = &Stats;


	//Window class
	WNDCLASSEXW WindowClass = {};
	WindowClass.cbSize = sizeof(WindowClass);
	WindowClass.lpfnWndProc = WindowProcedure;
	WindowClass.hInstance = Instance;
	WindowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	WindowClass.lpszClassName = L"ThreadedGameAudioDemoWindow";
	RegisterClassExW(&WindowClass);


	//Window
	float ScreenScale = (float)GetDpiForSystem() / 96.0f;
	RECT Size = {0, 0, (LONG)(CanvasWidth * ScreenScale), (LONG)(CanvasHeight * ScreenScale)};
	AdjustWindowRectEx(&Size, WS_OVERLAPPEDWINDOW, FALSE, 0);

	HWND Window = CreateWindowExW(0, WindowClass.lpszClassName, L"Threaded Game Audio Demo", WS_OVERLAPPEDWINDOW,
		CW_USEDEFAULT, CW_USEDEFAULT, Size.right - Size.left, Size.bottom - Size.top, nullptr, nullptr, Instance, &State);

	if (!Window)
	{
		Gdiplus::GdiplusShutdown(DrawingToken);
		return 1;
	}

	ShowWindow(Window, SW_SHOW);


	//Message loop
	MSG Message;
	while (GetMessageW(&Message, nullptr, 0, 0) > 0)
	{
		TranslateMessage(&Message);
		DispatchMessageW(&Message);
	}

	Gdiplus::GdiplusShutdown(DrawingToken);
	return 0;
}
