#include "windows.h"
#include "../PocketDigi/main/main.h"
#include "../PocketDigi/main/sliderpopup.h"

extern SliderPopup			s_SliderPopup;

extern int WINAPI SimWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPTSTR lpCmdLine, int nCmdShow);

int APIENTRY WinMain /*_tWinMain */(
	HINSTANCE hInstance, HINSTANCE hPrevInstance, 
	LPTSTR lpCmdLine, int nCmdShow)
{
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
