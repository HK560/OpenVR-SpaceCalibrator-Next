#include "stdafx.h"
#include "Calibration.h"
#include "Configuration.h"
#include "Localization.h"
#include "UIStyle.h"
#include "UserInterface.h"

#include <imgui/imgui.h>
#include <imgui/imgui_impl_glfw.h>
#include <imgui/imgui_impl_opengl3.h>
#include <GL/gl3w.h>
#include <GLFW/glfw3.h>
#include <openvr.h>
#include <direct.h>
#include <shellapi.h>
#include <fstream>
#include <vector>

#pragma comment(linker,"\"/manifestdependency:type='win32' \
name='Microsoft.Windows.Common-Controls' version='6.0.0.0' \
processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

#define OPENVR_APPLICATION_KEY "hk560.SpaceCalibratorNext"

extern "C" __declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
extern "C" __declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 0x00000001;

void CreateConsole()
{
	static bool created = false;
	if (!created)
	{
		AllocConsole();
		FILE *file = nullptr;
		freopen_s(&file, "CONIN$", "r", stdin);
		freopen_s(&file, "CONOUT$", "w", stdout);
		freopen_s(&file, "CONOUT$", "w", stderr);
		created = true;
	}
}

//#define DEBUG_LOGS

void GLFWErrorCallback(int error, const char* description)
{
	fprintf(stderr, "GLFW Error %d: %s\n", error, description);
}

void openGLDebugCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar *message, const void *userParam)
{
	fprintf(stderr, "OpenGL Debug %u: %.*s\n", id, length, message);
}

static void HandleCommandLine(LPWSTR lpCmdLine);

static GLFWwindow *glfwWindow = nullptr;
static vr::VROverlayHandle_t overlayMainHandle = 0, overlayThumbnailHandle = 0;
static GLuint fboHandle = 0, fboTextureHandle = 0;
static int fboTextureWidth = 0, fboTextureHeight = 0;

// 保持 1200x800 逻辑画布以放大 VR 内视觉比例，同时使用 1.5x FBO 超采样提升清晰度
static constexpr int kLogicalWidth = 1200;
static constexpr int kLogicalHeight = 800;
static constexpr float kFboSupersample = 1.5f;

static char cwd[MAX_PATH];

static std::wstring Utf8ToWide(const std::string &utf8)
{
	if (utf8.empty())
		return std::wstring();
	const int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
	if (len <= 0)
		return std::wstring();
	std::wstring wide(static_cast<size_t>(len), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, &wide[0], len);
	if (!wide.empty() && wide.back() == L'\0')
		wide.pop_back();
	return wide;
}

static void RebuildUIFontsIfNeeded()
{
	if (!ConsumeLocalizationFontsDirty())
		return;

	ImGuiIO &io = ImGui::GetIO();
	io.Fonts->Clear();
	LoadUIFonts(io.Fonts, GetActiveLanguage(), kFboSupersample);
	ImGui_ImplOpenGL3_DestroyFontsTexture();
	ImGui_ImplOpenGL3_CreateFontsTexture();
}

void CreateGLFWWindow(bool startMinimized = true, bool visible = true)
{
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_RESIZABLE, false);
	glfwWindowHint(GLFW_VISIBLE, visible ? GLFW_TRUE : GLFW_FALSE);

#ifdef DEBUG_LOGS
	glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GL_TRUE);
#endif

	fboTextureWidth = static_cast<int>(kLogicalWidth * kFboSupersample);
	fboTextureHeight = static_cast<int>(kLogicalHeight * kFboSupersample);

	glfwWindow = glfwCreateWindow(kLogicalWidth, kLogicalHeight, "Space Calibrator Next", NULL, NULL);
	if (!glfwWindow)
		throw std::runtime_error(Tr(TextId::ErrWindowCreateFailed));

	glfwMakeContextCurrent(glfwWindow);
	glfwSwapInterval(1);
	gl3wInit();

	if (startMinimized && visible)
		glfwIconifyWindow(glfwWindow);

#ifdef DEBUG_LOGS
	glDebugMessageCallback(openGLDebugCallback, nullptr);
	glEnable(GL_DEBUG_OUTPUT);
#endif

	ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
	io.IniFilename = nullptr;
	LoadUIFonts(io.Fonts, GetActiveLanguage(), kFboSupersample);
	ConsumeLocalizationFontsDirty();

	ImGui_ImplGlfw_InitForOpenGL(glfwWindow, true);
	ImGui_ImplOpenGL3_Init("#version 330");

	ApplyFlatTheme();

	glGenTextures(1, &fboTextureHandle);
	glBindTexture(GL_TEXTURE_2D, fboTextureHandle);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, fboTextureWidth, fboTextureHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	glGenFramebuffers(1, &fboHandle);
	glBindFramebuffer(GL_FRAMEBUFFER, fboHandle);
	glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, fboTextureHandle, 0);

	GLenum drawBuffers[1] = { GL_COLOR_ATTACHMENT0 };
	glDrawBuffers(1, drawBuffers);

	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
	{
		throw std::runtime_error(Tr(TextId::ErrFramebufferIncomplete));
	}
}

void TryCreateVROverlay()
{
	if (overlayMainHandle || !vr::VROverlay())
		return;

	vr::VROverlayError error = vr::VROverlay()->CreateDashboardOverlay(
		OPENVR_APPLICATION_KEY, "Space Calibrator Next",
		&overlayMainHandle, &overlayThumbnailHandle
	);

	if (error == vr::VROverlayError_KeyInUse)
	{
		throw std::runtime_error(Tr(TextId::ErrAnotherInstanceRunning));
	}
	else if (error != vr::VROverlayError_None)
	{
		throw std::runtime_error(TrFormat(TextId::ErrCreateOverlayFailedFmt, vr::VROverlay()->GetOverlayErrorNameFromEnum(error)));
	}

	vr::VROverlay()->SetOverlayWidthInMeters(overlayMainHandle, 3.0f);
	vr::VROverlay()->SetOverlayInputMethod(overlayMainHandle, vr::VROverlayInputMethod_Mouse);
	vr::VROverlay()->SetOverlayFlag(overlayMainHandle, vr::VROverlayFlags_SendVRDiscreteScrollEvents, true);

	std::string iconPath = cwd;
	iconPath += "\\icon.png";
	vr::VROverlay()->SetOverlayFromFile(overlayThumbnailHandle, iconPath.c_str());
}

void ActivateMultipleDrivers()
{
	vr::EVRSettingsError vrSettingsError;
	bool enabled = vr::VRSettings()->GetBool(vr::k_pch_SteamVR_Section, vr::k_pch_SteamVR_ActivateMultipleDrivers_Bool, &vrSettingsError);

	if (vrSettingsError != vr::VRSettingsError_None)
	{
		throw std::runtime_error(TrFormat(
			TextId::ErrReadSteamVRSettingFmt,
			vr::k_pch_SteamVR_ActivateMultipleDrivers_Bool,
			vr::VRSettings()->GetSettingsErrorNameFromEnum(vrSettingsError)));
	}

	if (!enabled)
	{
		vr::VRSettings()->SetBool(vr::k_pch_SteamVR_Section, vr::k_pch_SteamVR_ActivateMultipleDrivers_Bool, true, &vrSettingsError);
		if (vrSettingsError != vr::VRSettingsError_None)
		{
			throw std::runtime_error(TrFormat(
				TextId::ErrWriteSteamVRSettingFmt,
				vr::k_pch_SteamVR_ActivateMultipleDrivers_Bool,
				vr::VRSettings()->GetSettingsErrorNameFromEnum(vrSettingsError)));
		}

		std::cerr << "Enabled \"" << vr::k_pch_SteamVR_ActivateMultipleDrivers_Bool << "\" setting" << std::endl;
	}
	else
	{
		std::cerr << "\"" << vr::k_pch_SteamVR_ActivateMultipleDrivers_Bool << "\" setting previously enabled" << std::endl;
	}
}

void InitVR()
{
	auto initError = vr::VRInitError_None;
	vr::VR_Init(&initError, vr::VRApplication_Other);
	if (initError != vr::VRInitError_None)
	{
		auto error = vr::VR_GetVRInitErrorAsEnglishDescription(initError);
		throw std::runtime_error(TrFormat(TextId::ErrOpenVRInitFmt, error));
	}

	if (!vr::VR_IsInterfaceVersionValid(vr::IVRSystem_Version))
	{
		throw std::runtime_error(TrFormat(TextId::ErrOpenVRInterfaceOutdatedFmt, "IVRSystem_Version"));
	}
	else if (!vr::VR_IsInterfaceVersionValid(vr::IVRSettings_Version))
	{
		throw std::runtime_error(TrFormat(TextId::ErrOpenVRInterfaceOutdatedFmt, "IVRSettings_Version"));
	}
	else if (!vr::VR_IsInterfaceVersionValid(vr::IVROverlay_Version))
	{
		throw std::runtime_error(TrFormat(TextId::ErrOpenVRInterfaceOutdatedFmt, "IVROverlay_Version"));
	}

	ActivateMultipleDrivers();
}

void RunLoop()
{
	while (!glfwWindowShouldClose(glfwWindow))
	{
		TryCreateVROverlay();

		double time = glfwGetTime();
		CalibrationTick(time);

		bool dashboardVisible = false;
		int width, height;
		glfwGetFramebufferSize(glfwWindow, &width, &height);

		if (overlayMainHandle && vr::VROverlay())
		{
			auto &io = ImGui::GetIO();
			dashboardVisible = vr::VROverlay()->IsActiveDashboardOverlay(overlayMainHandle);

			static bool keyboardOpen = false, keyboardJustClosed = false;

			// After closing the keyboard, this code waits one frame for ImGui to pick up the new text from SetActiveText
			// before clearing the active widget. Then it waits another frame before allowing the keyboard to open again,
			// otherwise it will do so instantly since WantTextInput is still true on the second frame.
			if (keyboardJustClosed && keyboardOpen)
			{
				ImGui::ClearActiveID();
				keyboardOpen = false;
			}
			else if (keyboardJustClosed)
			{
				keyboardJustClosed = false;
			}
			else if (!io.WantTextInput)
			{
				// User might close the keyboard without hitting Done, so we unset the flag to allow it to open again.
				keyboardOpen = false;
			}
			else if (io.WantTextInput && !keyboardOpen && !keyboardJustClosed)
			{
				char buf[0x400];
				ImGui::GetActiveText(buf, sizeof buf);
				buf[0x3ff] = 0;
				uint32_t unFlags = 0; // EKeyboardFlags 

				vr::VROverlay()->ShowKeyboardForOverlay(
					overlayMainHandle, vr::k_EGamepadTextInputModeNormal, vr::k_EGamepadTextInputLineModeSingleLine,
					unFlags, "Space Calibrator Next", sizeof buf, buf, 0
				);
				keyboardOpen = true;
			}

			vr::VREvent_t vrEvent;
			while (vr::VROverlay()->PollNextOverlayEvent(overlayMainHandle, &vrEvent, sizeof(vrEvent)))
			{
				switch (vrEvent.eventType) {
				case vr::VREvent_MouseMove:
					io.MousePos.x = vrEvent.data.mouse.x;
					io.MousePos.y = vrEvent.data.mouse.y;
					break;
				case vr::VREvent_MouseButtonDown:
					io.MouseDown[vrEvent.data.mouse.button == vr::VRMouseButton_Left ? 0 : 1] = true;
					break;
				case vr::VREvent_MouseButtonUp:
					io.MouseDown[vrEvent.data.mouse.button == vr::VRMouseButton_Left ? 0 : 1] = false;
					break;
				case vr::VREvent_ScrollDiscrete:
					io.MouseWheelH += vrEvent.data.scroll.xdelta * 360.0f * 8.0f;
					io.MouseWheel += vrEvent.data.scroll.ydelta * 360.0f * 8.0f;
					break;
				case vr::VREvent_KeyboardDone: {
					char buf[0x400];
					vr::VROverlay()->GetKeyboardText(buf, sizeof buf);
					ImGui::SetActiveText(buf, sizeof buf);
					keyboardJustClosed = true;
					break;
				}
				case vr::VREvent_Quit:
					return;
				}
			}
		}

		{
			ImGuiIO &io = ImGui::GetIO();
			io.DisplaySize = ImVec2(static_cast<float>(kLogicalWidth), static_cast<float>(kLogicalHeight));
			io.DisplayFramebufferScale = ImVec2(kFboSupersample, kFboSupersample);
		}

		RebuildUIFontsIfNeeded();
		ImGui_ImplGlfw_SetReadMouseFromGlfw(!dashboardVisible);
		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplGlfw_NewFrame();
		ImGui::NewFrame();

		BuildMainWindow(dashboardVisible);

		ImGui::Render();

		glBindFramebuffer(GL_FRAMEBUFFER, fboHandle);
		glViewport(0, 0, fboTextureWidth, fboTextureHeight);
		glClearColor(0, 0, 0, 1);
		glClear(GL_COLOR_BUFFER_BIT);

		ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		if (width && height)
		{
			glBindFramebuffer(GL_READ_FRAMEBUFFER, fboHandle);
			glBlitFramebuffer(0, 0, fboTextureWidth, fboTextureHeight, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
			glfwSwapBuffers(glfwWindow);
		}

		if (dashboardVisible)
		{
			vr::Texture_t vrTex;
			vrTex.eType = vr::TextureType_OpenGL;
			vrTex.eColorSpace = vr::ColorSpace_Auto;

			vrTex.handle = (void *)
#if defined _WIN64 || defined _LP64
			(uint64_t)
#endif
				fboTextureHandle;

			// Overlay 鼠标映射必须保持与 ImGui 逻辑坐标系一致，避免 1.5x 超采样后点击偏移
			vr::HmdVector2_t mouseScale = { static_cast<float>(kLogicalWidth), static_cast<float>(kLogicalHeight) };

			vr::VROverlay()->SetOverlayTexture(overlayMainHandle, &vrTex);
			vr::VROverlay()->SetOverlayMouseScale(overlayMainHandle, &mouseScale);
		}

		const double dashboardInterval = 1.0 / 90.0; // fps
		double waitEventsTimeout = CalCtx.wantedUpdateInterval;

		if (dashboardVisible && waitEventsTimeout > dashboardInterval)
			waitEventsTimeout = dashboardInterval;

		glfwWaitEventsTimeout(waitEventsTimeout);
	}
}

void RunPreviewLoop()
{
	while (!glfwWindowShouldClose(glfwWindow))
	{
		int width, height;
		glfwGetFramebufferSize(glfwWindow, &width, &height);

		{
			ImGuiIO &io = ImGui::GetIO();
			io.DisplaySize = ImVec2(static_cast<float>(kLogicalWidth), static_cast<float>(kLogicalHeight));
			io.DisplayFramebufferScale = ImVec2(kFboSupersample, kFboSupersample);
		}

		RebuildUIFontsIfNeeded();
		ImGui_ImplGlfw_SetReadMouseFromGlfw(true);
		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplGlfw_NewFrame();
		ImGui::NewFrame();

		BuildPreviewWindow(glfwGetTime());

		ImGui::Render();

		glBindFramebuffer(GL_FRAMEBUFFER, fboHandle);
		glViewport(0, 0, fboTextureWidth, fboTextureHeight);
		glClearColor(0, 0, 0, 1);
		glClear(GL_COLOR_BUFFER_BIT);

		ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		if (width && height)
		{
			glBindFramebuffer(GL_READ_FRAMEBUFFER, fboHandle);
			glBlitFramebuffer(0, 0, fboTextureWidth, fboTextureHeight, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
			glfwSwapBuffers(glfwWindow);
		}

		glfwWaitEventsTimeout(1.0 / 60.0);
	}
}

bool SaveFramebufferRGBA(const std::wstring &path)
{
	std::vector<unsigned char> pixels(static_cast<size_t>(fboTextureWidth) * static_cast<size_t>(fboTextureHeight) * 4);
	glBindFramebuffer(GL_FRAMEBUFFER, fboHandle);
	glReadPixels(0, 0, fboTextureWidth, fboTextureHeight, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
	glBindFramebuffer(GL_FRAMEBUFFER, 0);

	std::ofstream out(path, std::ios::binary | std::ios::trunc);
	if (!out.is_open())
		return false;
	out.write(reinterpret_cast<const char *>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
	return out.good();
}

void RunPreviewCapture(const std::wstring &outDir)
{
	CreateDirectoryW(outDir.c_str(), nullptr);
	SetPreviewShowSwitcher(false);

	struct CaptureScene
	{
		int presetIndex;
		int tabIndex;
		const wchar_t *fileName;
		double animTime;
	};

	const CaptureScene scenes[] = {
		{ 0, 0, L"01_main_uncalibrated.raw", 1.15 },
		{ 1, 0, L"02_main_calibrated.raw", 1.15 },
		{ 1, 1, L"03_tab_advanced.raw", 1.15 },
		{ 2, 0, L"04_modal_calibrating_good.raw", 1.15 },
		{ 3, 0, L"05_modal_calibrating_toofast.raw", 1.15 },
		{ 6, 0, L"06_modal_completed.raw", 1.15 },
		{ 7, 0, L"07_continuous_running.raw", 1.15 },
		{ 8, 0, L"08_continuous_warning.raw", 1.15 },
	};

	for (size_t i = 0; i < sizeof(scenes) / sizeof(scenes[0]); ++i)
	{
		SetPreviewState(scenes[i].presetIndex, scenes[i].tabIndex);
		RebuildUIFontsIfNeeded();

		// 连续渲染多帧确保弹窗与自动布局稳定
		for (int frame = 0; frame < 4; ++frame)
		{
			ImGuiIO &io = ImGui::GetIO();
			io.DisplaySize = ImVec2(static_cast<float>(kLogicalWidth), static_cast<float>(kLogicalHeight));
			io.DisplayFramebufferScale = ImVec2(kFboSupersample, kFboSupersample);
			ImGui_ImplOpenGL3_NewFrame();
			ImGui_ImplGlfw_NewFrame();
			ImGui::NewFrame();

			BuildPreviewWindow(scenes[i].animTime);

			ImGui::Render();

			glBindFramebuffer(GL_FRAMEBUFFER, fboHandle);
			glViewport(0, 0, fboTextureWidth, fboTextureHeight);
			glClearColor(0, 0, 0, 1);
			glClear(GL_COLOR_BUFFER_BIT);

			ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
			glBindFramebuffer(GL_FRAMEBUFFER, 0);
		}

		std::wstring fullPath = outDir;
		if (!fullPath.empty() && fullPath.back() != L'\\' && fullPath.back() != L'/')
			fullPath += L"\\";
		fullPath += scenes[i].fileName;
		if (!SaveFramebufferRGBA(fullPath))
			throw std::runtime_error("Failed to write preview capture frame");
	}
}

int APIENTRY wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance, _In_ LPWSTR lpCmdLine, _In_ int nCmdShow)
{
	_getcwd(cwd, MAX_PATH);

	bool previewMode = false;
	bool previewCaptureMode = false;
	std::wstring captureOutDir;
	std::string cliLanguagePref;

	int argc = 0;
	LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (argv)
	{
		for (int i = 1; i < argc; ++i)
		{
			if (lstrcmpW(argv[i], L"-preview") == 0)
			{
				previewMode = true;
			}
			else if (lstrcmpW(argv[i], L"-preview-capture") == 0 && (i + 1) < argc)
			{
				previewCaptureMode = true;
				captureOutDir = argv[++i];
			}
			else if (lstrcmpW(argv[i], L"-lang") == 0 && (i + 1) < argc)
			{
				const std::wstring wideLang = argv[++i];
				const int utf8Len = WideCharToMultiByte(CP_UTF8, 0, wideLang.c_str(), -1, nullptr, 0, nullptr, nullptr);
				if (utf8Len > 1)
				{
					cliLanguagePref.assign(static_cast<size_t>(utf8Len - 1), '\0');
					WideCharToMultiByte(CP_UTF8, 0, wideLang.c_str(), -1, &cliLanguagePref[0], utf8Len, nullptr, nullptr);
				}
			}
		}
		LocalFree(argv);
	}

	if (!previewMode && !previewCaptureMode)
		HandleCommandLine(lpCmdLine);

	const std::string initialLanguagePref = !cliLanguagePref.empty()
		? NormalizeLanguagePreference(cliLanguagePref)
		: ((previewMode || previewCaptureMode) ? std::string("auto") : LoadSavedLanguagePreference());
	SetLanguagePreference(initialLanguagePref);
	CalCtx.languagePreference = GetLanguagePreference();

#ifdef DEBUG_LOGS
	CreateConsole();
#endif

	if (!glfwInit())
	{
		const std::wstring msg = Utf8ToWide(Tr(TextId::ErrGlfwInitFailed));
		const std::wstring title = Utf8ToWide(Tr(TextId::ErrRuntimeTitle));
		MessageBoxW(nullptr, msg.c_str(), title.c_str(), 0);
		return 0;
	}

	glfwSetErrorCallback(GLFWErrorCallback);

	try {
		if (previewCaptureMode)
		{
			CreateGLFWWindow(false, false);
			RunPreviewCapture(captureOutDir);
		}
		else if (previewMode)
		{
			CreateGLFWWindow(false, true);
			RunPreviewLoop();
		}
		else
		{
			InitVR();
			CreateGLFWWindow(true, true);
			InitCalibrator();
			LoadProfile(CalCtx);
			RunLoop();

			vr::VR_Shutdown();
		}

		if (fboHandle)
			glDeleteFramebuffers(1, &fboHandle);

		if (fboTextureHandle)
			glDeleteTextures(1, &fboTextureHandle);

		ImGui_ImplOpenGL3_Shutdown();
		ImGui_ImplGlfw_Shutdown();
		ImGui::DestroyContext();
	}
	catch (std::runtime_error &e)
	{
		std::cerr << "Runtime error: " << e.what() << std::endl;
		// 错误信息以 UTF-8 保存，需显式按 UTF-8 转换为宽字符，避免乱码
		const std::wstring message = Utf8ToWide(e.what());
		const std::wstring title = Utf8ToWide(Tr(TextId::ErrRuntimeTitle));
		MessageBoxW(nullptr, message.c_str(), title.c_str(), 0);
	}

	if (glfwWindow)
		glfwDestroyWindow(glfwWindow);

	glfwTerminate();
	return 0;
}

static void HandleCommandLine(LPWSTR lpCmdLine)
{
	if (lstrcmp(lpCmdLine, L"-openvrpath") == 0)
	{
		auto vrErr = vr::VRInitError_None;
		vr::VR_Init(&vrErr, vr::VRApplication_Utility);
		if (vrErr == vr::VRInitError_None)
		{
			char cruntimePath[MAX_PATH] = { 0 };
			unsigned int pathLen;
			vr::VR_GetRuntimePath(cruntimePath, MAX_PATH, &pathLen);

			printf("%s", cruntimePath);
			vr::VR_Shutdown();
			exit(0);
		}
		fprintf(stderr, "Failed to initialize OpenVR: %s\n", vr::VR_GetVRInitErrorAsEnglishDescription(vrErr));
		vr::VR_Shutdown();
		exit(-2);
	}
	else if (lstrcmp(lpCmdLine, L"-installmanifest") == 0)
	{
		auto vrErr = vr::VRInitError_None;
		vr::VR_Init(&vrErr, vr::VRApplication_Utility);
		if (vrErr == vr::VRInitError_None)
		{
			if (vr::VRApplications()->IsApplicationInstalled(OPENVR_APPLICATION_KEY))
			{
				char oldWd[MAX_PATH] = { 0 };
				auto vrAppErr = vr::VRApplicationError_None;
				vr::VRApplications()->GetApplicationPropertyString(OPENVR_APPLICATION_KEY, vr::VRApplicationProperty_WorkingDirectory_String, oldWd, MAX_PATH, &vrAppErr);
				if (vrAppErr != vr::VRApplicationError_None)
				{
					fprintf(stderr, "Failed to get old working dir, skipping removal: %s\n", vr::VRApplications()->GetApplicationsErrorNameFromEnum(vrAppErr));
				}
				else
				{
					std::string manifestPath = oldWd;
					manifestPath += "\\manifest.vrmanifest";
					std::cout << "Removing old manifest path: " << manifestPath << std::endl;
					vr::VRApplications()->RemoveApplicationManifest(manifestPath.c_str());
				}
			}
			std::string manifestPath = cwd;
			manifestPath += "\\manifest.vrmanifest";
			std::cout << "Adding manifest path: " << manifestPath << std::endl;
			auto vrAppErr = vr::VRApplications()->AddApplicationManifest(manifestPath.c_str());
			int exitCode = 0;
			if (vrAppErr != vr::VRApplicationError_None)
			{
				fprintf(stderr, "Failed to add manifest: %s\n", vr::VRApplications()->GetApplicationsErrorNameFromEnum(vrAppErr));
				exitCode = 1;
			}
			else
			{
				vr::VRApplications()->SetApplicationAutoLaunch(OPENVR_APPLICATION_KEY, true);
			}
			vr::VR_Shutdown();
			exit(exitCode);
		}
		fprintf(stderr, "Failed to initialize OpenVR: %s\n", vr::VR_GetVRInitErrorAsEnglishDescription(vrErr));
		vr::VR_Shutdown();
		exit(1);
	}
	else if (lstrcmp(lpCmdLine, L"-removemanifest") == 0)
	{
		auto vrErr = vr::VRInitError_None;
		vr::VR_Init(&vrErr, vr::VRApplication_Utility);
		if (vrErr == vr::VRInitError_None)
		{
			if (vr::VRApplications()->IsApplicationInstalled(OPENVR_APPLICATION_KEY))
			{
				std::string manifestPath = cwd;
				manifestPath += "\\manifest.vrmanifest";
				std::cout << "Removing manifest path: " << manifestPath << std::endl;
				vr::VRApplications()->RemoveApplicationManifest(manifestPath.c_str());
			}
			vr::VR_Shutdown();
			exit(0);
		}
		fprintf(stderr, "Failed to initialize OpenVR: %s\n", vr::VR_GetVRInitErrorAsEnglishDescription(vrErr));
		vr::VR_Shutdown();
		exit(-2);
	}
	else if (lstrcmp(lpCmdLine, L"-activatemultipledrivers") == 0)
	{
		int ret = -2;
		auto vrErr = vr::VRInitError_None;
		vr::VR_Init(&vrErr, vr::VRApplication_Utility);
		if (vrErr == vr::VRInitError_None)
		{
			try
			{
				ActivateMultipleDrivers();
				ret = 0;
			}
			catch (std::runtime_error &e)
			{
				std::cerr << e.what() << std::endl;
			}
		}
		else
		{
			fprintf(stderr, "Failed to initialize OpenVR: %s\n", vr::VR_GetVRInitErrorAsEnglishDescription(vrErr));
		}
		vr::VR_Shutdown();
		exit(ret);
	}
}
