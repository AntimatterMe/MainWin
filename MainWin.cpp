#include "framework.h"
#include "MainWin.h"
#include <string>
#include <vector>
#include <Dbt.h>
#include <SetupAPI.h>
#include <winusb.h>
#include <strsafe.h>
#include <cstdlib>
#include <combaseapi.h>
#include <windows.h>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "winusb.lib")
#pragma comment(lib, "Shlwapi.lib")

#define MAX_LOADSTRING              100
#define IDC_LISTBOX_1               101
#define ListBox_1_TitleText         102
// Global Variables
HINSTANCE hInst;
WCHAR szTitle[MAX_LOADSTRING];
WCHAR szWindowClass[MAX_LOADSTRING];
HFONT hFont;
HWND hListBox = nullptr;
HWND hTitle = nullptr;
uint8_t lbIndex = 0;
uint8_t inBuffer[64];
uint8_t outBuffer[64];

// Device enumeration
std::vector<std::wstring> g_deviceStrings;
std::vector<std::wstring> g_devicePaths;
std::wstring g_inputBuffer;
int DeviceIndex = -1;

// USB handles
HANDLE deviceHandle = INVALID_HANDLE_VALUE;
WINUSB_INTERFACE_HANDLE usbHandle = INVALID_HANDLE_VALUE;

enum connectionStatus { isConnected, notConnected };
connectionStatus Connection;

// USB device GUID
GUID InterfaceClassGuid = { 0x2b8a8216, 0xc82a, 0x4a91, {0xa8, 0xbc, 0xa1, 0x21, 0x29, 0xd2, 0xd7, 0x0b} };

// Forward declarations
ATOM MyRegisterClass(HINSTANCE hInstance);
BOOL InitInstance(HINSTANCE, int);
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK About(HWND, UINT, WPARAM, LPARAM);

void FindMainBrain(HWND hWnd);
void SelectDevice(HWND hWnd, int deviceIndex);
void TranslateCMD(HWND hWnd, uint8_t cmd);
ULONG USB_TX(HWND hWnd);
void USB_RX(HWND hWnd);

//The Device Programs and Listbox stuff
typedef struct _COMMANDS
{
    TCHAR progName[MAX_PATH];
} devicePrograms;

devicePrograms ProgramList[] =
{
    { TEXT("Test Connection to MainBrain") },
    { TEXT("Send Message") },
    { TEXT("Display Backlight") },
    { TEXT("Flash Utilities") },
    { TEXT("SRAM Utilities")},
    { TEXT("Reset Device") }
};
int APIENTRY wWinMain(
    _In_ HINSTANCE hInstance,
    _In_opt_ HINSTANCE hPrevInstance,
    _In_ LPWSTR lpCmdLine,
    _In_ int nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

    LoadStringW(hInstance, IDS_APP_TITLE, szTitle, MAX_LOADSTRING);
    LoadStringW(hInstance, IDC_MAINWIN, szWindowClass, MAX_LOADSTRING);
    MyRegisterClass(hInstance);

    if (!InitInstance(hInstance, nCmdShow))
        return FALSE;

    HACCEL hAccelTable = LoadAccelerators(hInstance, MAKEINTRESOURCE(IDC_MAINWIN));
    MSG msg;

    while (GetMessage(&msg, nullptr, 0, 0))
    {
        if (!TranslateAccelerator(msg.hwnd, hAccelTable, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }
    return static_cast<int>(msg.wParam);
}

// Register window class
ATOM MyRegisterClass(HINSTANCE hInstance)
{
    WNDCLASSEXW wcex{};
    wcex.cbSize = sizeof(WNDCLASSEX);
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = WndProc;
    wcex.hInstance = hInstance;
    wcex.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_MAINWIN));
    wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wcex.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wcex.lpszMenuName = MAKEINTRESOURCEW(IDC_MAINWIN);
    wcex.lpszClassName = szWindowClass;
    wcex.hIconSm = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_SMALL));
    return RegisterClassExW(&wcex);
}

// Initialize instance
BOOL InitInstance(HINSTANCE hInstance, int nCmdShow)
{
    hInst = hInstance;

    HWND hWnd = CreateWindowW(
        szWindowClass, szTitle,
        WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, 0, 800, 500,
        nullptr, nullptr, hInstance, nullptr);

    if (!hWnd) return FALSE;

    ShowWindow(hWnd, nCmdShow);
    UpdateWindow(hWnd);

    // Register for device notifications
    DEV_BROADCAST_DEVICEINTERFACE NotificationFilter{};
    NotificationFilter.dbcc_size = sizeof(NotificationFilter);
    NotificationFilter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    NotificationFilter.dbcc_classguid = InterfaceClassGuid;
    RegisterDeviceNotification(hWnd, &NotificationFilter, DEVICE_NOTIFY_WINDOW_HANDLE);

    FindMainBrain(hWnd);
    return TRUE;
}

// Main window procedure
LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_DEVICECHANGE:
        if (lParam)
        {
            PDEV_BROADCAST_HDR hdr = (PDEV_BROADCAST_HDR)lParam;
            if ((wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE)
                && hdr->dbch_devicetype == DBT_DEVTYP_DEVICEINTERFACE)
            {
                FindMainBrain(hWnd);
            }
        }
        break;

    case WM_CHAR:
        if (wParam >= L'0' && wParam <= L'9')
        {
            int index = static_cast<int>(wParam - L'0');
            DeviceIndex = index;
            SelectDevice(hWnd, index);
            g_inputBuffer = std::to_wstring(index);
            InvalidateRect(hWnd, NULL, TRUE);
        }
        break;
    case WM_CTLCOLORSTATIC:
    {
        HDC hdcStatic = (HDC)wParam;
        HWND hwndCtrl = (HWND)lParam;

        if (hwndCtrl == hTitle)
        {
            SetBkMode(hdcStatic, TRANSPARENT); // make background transparent
            SetTextColor(hdcStatic, RGB(0, 0, 0)); // optional: set text color
            return (LRESULT)GetStockObject(NULL_BRUSH); // transparent brush
        }
        break;
    }    
    case WM_COMMAND:
    {
        int wmEvent = HIWORD(wParam);
        int wmId = LOWORD(wParam);

        switch (wmId)
        {
        case IDC_LISTBOX_1:
            if (wmEvent == LBN_SELCHANGE)
            {
                lbIndex = (BYTE)SendMessage(GetDlgItem(hWnd, IDC_LISTBOX_1), LB_GETCURSEL, NULL, NULL);
            }
            if (wmEvent == LBN_DBLCLK)
            {
                TranslateCMD(hWnd, (lbIndex + 1));
            }

            InvalidateRect(hWnd, NULL, TRUE);
            UpdateWindow(hWnd);
            break;
        case IDM_ABOUT:
            DialogBox(hInst, MAKEINTRESOURCE(IDD_ABOUTBOX), hWnd, About);
            break;
        case IDM_EXIT:
            DestroyWindow(hWnd);
            break;
        default:
            return DefWindowProc(hWnd, message, wParam, lParam);
        }
    }
    break;

    case WM_CREATE:
    {
        hFont = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_OUTLINE_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, VARIABLE_PITCH, L"Consolas");
        Connection = notConnected;

        // Create list box and title static text
        hListBox = CreateWindow(L"LISTBOX", NULL, WS_CHILD | WS_BORDER | SW_HIDE | WS_VSCROLL | LBS_NOTIFY,
            20, 60, 400, 300, hWnd, (HMENU)IDC_LISTBOX_1, NULL, NULL);
        hTitle = CreateWindow(L"STATIC", L"Utilities", SS_CENTER | WS_CHILD | SW_HIDE,
            170, 40, 100, 15, hWnd, (HMENU)ListBox_1_TitleText, NULL, NULL);

        //Load Command List into ListBox
        for (int i = 0; i < ARRAYSIZE(ProgramList); i++)
        {
            SendMessage(GetDlgItem(hWnd, IDC_LISTBOX_1), LB_ADDSTRING, NULL, (LPARAM)ProgramList[i].progName);
            // Set the array index of the Listbox as item data.
            // This enables us to retrieve the item from the array
            // even after the items are sorted by the list box.
            SendMessage(GetDlgItem(hWnd, IDC_LISTBOX_1), LB_SETITEMDATA, NULL, (LPARAM)i);
        }

        // Apply the font immediately
        SendMessageW(hListBox, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(hTitle, WM_SETFONT, (WPARAM)hFont, TRUE);
    }
        break;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        HFONT oldFont = (HFONT)SelectObject(hdc, hFont);

        int x = 10, y = 10, lineHeight = 20;
        for (const auto& line : g_deviceStrings)
        {
            TextOutW(hdc, x, y, line.c_str(), static_cast<int>(line.size()));
            y += lineHeight;
        }

        SelectObject(hdc, oldFont);
        EndPaint(hWnd, &ps);
    }
    break;

    case WM_DESTROY:
        if (usbHandle != INVALID_HANDLE_VALUE)
            WinUsb_Free(usbHandle);
        if (deviceHandle != INVALID_HANDLE_VALUE)
            CloseHandle(deviceHandle);
        DeleteObject(hFont);
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

// About dialog
INT_PTR CALLBACK About(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);
    switch (message)
    {
    case WM_INITDIALOG: return (INT_PTR)TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
        {
            EndDialog(hDlg, LOWORD(wParam));
            return (INT_PTR)TRUE;
        }
        break;
    }
    return (INT_PTR)FALSE;
}

void FindMainBrain(HWND hWnd)
{
    g_deviceStrings.clear();
    g_devicePaths.clear();
    g_deviceStrings.push_back(L"Devices:");

    HDEVINFO deviceInfo = SetupDiGetClassDevs(&InterfaceClassGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (deviceInfo == INVALID_HANDLE_VALUE)
    {
        DWORD err = GetLastError();
        MessageBoxW(hWnd, (std::wstring(L"SetupDiGetClassDevs failed. Error: ") + std::to_wstring(err)).c_str(), L"Error", MB_OK | MB_ICONERROR);
        return;
    }

    SP_DEVICE_INTERFACE_DATA interfaceData{};
    interfaceData.cbSize = sizeof(SP_DEVICE_INTERFACE_DATA);

    for (DWORD index = 0; ; ++index)
    {
        if (!SetupDiEnumDeviceInterfaces(deviceInfo, nullptr, &InterfaceClassGuid, index, &interfaceData))
        {
            DWORD lastErr = GetLastError();
            if (lastErr == ERROR_NO_MORE_ITEMS)
                break;
            else
            {
                MessageBoxW(hWnd, (std::wstring(L"SetupDiEnumDeviceInterfaces failed. Error: ") + std::to_wstring(lastErr)).c_str(), L"Error", MB_OK | MB_ICONERROR);
                break;
            }
        }

        // Get required buffer size
        DWORD requiredSize = 0;
        SetupDiGetDeviceInterfaceDetail(deviceInfo, &interfaceData, nullptr, 0, &requiredSize, nullptr);
        if (requiredSize == 0) continue;

        // Use vector to automatically manage memory
        std::vector<BYTE> detailBuffer(requiredSize);
        auto detailData = reinterpret_cast<PSP_DEVICE_INTERFACE_DETAIL_DATA>(detailBuffer.data());
        detailData->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA);

        if (!SetupDiGetDeviceInterfaceDetail(deviceInfo, &interfaceData, detailData, requiredSize, nullptr, nullptr))
            continue;

        wchar_t indexBuf[16]; _itow_s(index, indexBuf, _countof(indexBuf), 10);
        wchar_t guidBuf[64]{};
        (void)StringFromGUID2(interfaceData.InterfaceClassGuid, guidBuf, _countof(guidBuf));

        g_deviceStrings.push_back(L"Index: " + std::wstring(indexBuf));
        g_deviceStrings.push_back(L"GUID  : " + std::wstring(guidBuf));
        g_deviceStrings.push_back(L"Path  : " + std::wstring(detailData->DevicePath));
        g_deviceStrings.push_back(L"");

        g_devicePaths.push_back(std::wstring(detailData->DevicePath));
    }

    if (g_devicePaths.empty())
        g_deviceStrings.push_back(L"No matching interfaces found!");
    else
    {
        g_deviceStrings.push_back(L"");
        g_deviceStrings.push_back(L"Enter the device index (0-9) to connect ...");
    }

    InvalidateRect(hWnd, nullptr, TRUE);
    UpdateWindow(hWnd);

    SetupDiDestroyDeviceInfoList(deviceInfo);

}

void SelectDevice(HWND hWnd, int deviceIndex)
{
    if (deviceIndex < 0 || deviceIndex >= static_cast<int>(g_devicePaths.size()))
    {
        MessageBoxW(hWnd, (L"Invalid device index: " + std::to_wstring(deviceIndex)).c_str(), L"SelectDevice", MB_OK | MB_ICONWARNING);
        return;
    }

    if (usbHandle != INVALID_HANDLE_VALUE) { WinUsb_Free(usbHandle); usbHandle = INVALID_HANDLE_VALUE; }
    if (deviceHandle != INVALID_HANDLE_VALUE) { CloseHandle(deviceHandle); deviceHandle = INVALID_HANDLE_VALUE; }

    const std::wstring& path = g_devicePaths[deviceIndex];
    deviceHandle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);

    if (deviceHandle == INVALID_HANDLE_VALUE)
    {
        DWORD err = GetLastError();
        MessageBoxW(hWnd, (L"Failed to open device path:\r\n" + path + L"\r\nError: " + std::to_wstring(err)).c_str(),
            L"CreateFile Error", MB_OK | MB_ICONERROR);
        return;
    }

    if (!WinUsb_Initialize(deviceHandle, &usbHandle))
    {
        DWORD err = GetLastError();
        MessageBoxW(hWnd, (L"WinUsb_Initialize failed. Error: " + std::to_wstring(err)).c_str(),
            L"WinUSB Error", MB_OK | MB_ICONERROR);
        CloseHandle(deviceHandle);
        deviceHandle = INVALID_HANDLE_VALUE;
        usbHandle = INVALID_HANDLE_VALUE;
        return;
    }

    // Mark as connected
    Connection = isConnected;

    // Clear previous device text and show "Connected"
    g_deviceStrings.clear();
    g_deviceStrings.push_back(L"Connected ... ");

    //MessageBoxW(hWnd, (L"Connected to device index " + std::to_wstring(deviceIndex)).c_str(),
    //    L"Connected", MB_OK | MB_ICONINFORMATION);

    ShowWindow(hListBox, SW_SHOW);
    ShowWindow(hTitle, SW_SHOW);

    InvalidateRect(hWnd, nullptr, TRUE);
    UpdateWindow(hWnd);

   //ShowWindow(GetDlgItem(hWnd, IDC_LISTBOX_1), SW_SHOW);
    //ShowWindow(GetDlgItem(hWnd, ListBox_1_TitleText), SW_SHOW);
}

void TranslateCMD(HWND hWnd, uint8_t cmd)
{
    switch (cmd)
    {
        //Data transfer test
        case 1:
        {
            outBuffer[0] = 1;
            ULONG bytesSent = USB_TX(hWnd);

            USB_RX(hWnd);

            if (inBuffer[0] == 0x55)
            {
                MessageBoxW(hWnd, (L"WinUsb Test Data (85)--> " + std::to_wstring(inBuffer[0])).c_str(),
                    L"Success!", MB_OK | MB_ICONINFORMATION);
            }
            else
            {
                MessageBoxW(hWnd, (L"WinUsb Test Data (85)--> " + std::to_wstring(inBuffer[0])).c_str(),
                    L"WinUSB Error", MB_OK | MB_ICONERROR);
            }
        }
            break;
        //Send message
        case 2:
        {
            outBuffer[0] = 2;
            ULONG bytesSent = USB_TX(hWnd);
        }
            break;
        //Set the backlight
        case 3:
        {
            outBuffer[0] = 3;
            outBuffer[1] = 1;
            ULONG bytesSent = USB_TX(hWnd);
        }
            break;
    }
}

ULONG USB_TX(HWND hWnd)
{
    ULONG bytesSent = 0;
   
    //Send the command to the OUT endpoint 0x01
    BOOL status = WinUsb_WritePipe(usbHandle, 0x01, outBuffer, sizeof(outBuffer), &bytesSent, NULL);

    if (!status)
    {
        DWORD err = GetLastError();
        MessageBoxW(hWnd,
            (L"WinUsb_WritePipe failed. Error: " + std::to_wstring(err)).c_str(),
            L"WinUSB Error", MB_OK | MB_ICONERROR);
        return 0;
    }

    return bytesSent;
}

void USB_RX(HWND hWnd)
{
    ULONG bytesRead = 0;

    OVERLAPPED ovl = {};
    ovl.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);

        BOOL result = WinUsb_ReadPipe(usbHandle, 0x82, inBuffer, sizeof(inBuffer), &bytesRead, &ovl);
    if (!result)
    {
        if (GetLastError() == ERROR_IO_PENDING)
        {
            // Wait for a maximum of 500ms
            DWORD wait = WaitForSingleObject(ovl.hEvent, 500);
            if (wait == WAIT_OBJECT_0)
            {
                // Completed successfully
                ResetEvent(ovl.hEvent);
            }
            else
            {
                // Timeout or error
                MessageBoxW(hWnd, L"No response from device.", L"Timeout", MB_OK | MB_ICONERROR);
                CloseHandle(ovl.hEvent);
                return;
            }
        }
        else
        {
            MessageBoxW(hWnd, L"ReadPipe failed", L"Error", MB_OK | MB_ICONERROR);
            CloseHandle(ovl.hEvent);
            return;
        }
    }
}