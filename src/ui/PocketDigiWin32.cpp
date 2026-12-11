#include "windows.h"
#include "main.h"
#include "sliderpopup.h"
#include "sstv_view.h"

extern SliderPopup			s_SliderPopup;

extern int WINAPI SimWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPTSTR lpCmdLine, int nCmdShow);
extern void main_parse_startup_flags(const wchar_t *wcmd);

int APIENTRY WinMain /*_tWinMain */(
	HINSTANCE hInstance, HINSTANCE hPrevInstance, 
	LPTSTR lpCmdLine, int nCmdShow)
{
	if (lpCmdLine != NULL && lpCmdLine[0] != '\0') {
		wchar_t wcmd[1024];
		int smoke_rc = 0;
		wcmd[0] = L'\0';
		MultiByteToWideChar(CP_ACP, 0, lpCmdLine, -1, wcmd, 1024);
		if (sstv_view_try_cli_smoke(wcmd, &smoke_rc))
			return smoke_rc;
		main_parse_startup_flags(wcmd);
	}
	int res = SimWinMain(hInstance, hPrevInstance, lpCmdLine, nCmdShow);
	if (res != 0)
		return res;

	// Main message loop:
	MSG msg;
	while (GetMessage(&msg, NULL, 0, 0)) {
		if (! sliderpopup_pretranslate_message(&s_SliderPopup, &msg) &&
			! main_pretranslate_message(&msg)) {
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
	}

	return msg.wParam;
}

extern "C" {

void trx_set_scope(int *data, int len, BOOL autoscale)
{
}

}
