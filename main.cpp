// ============================================================================
//  电脑倒计时关机 / 重启工具
//  纯键盘操作（无图形界面），定时单位：分钟
//  作者：@我是电脑糕手
//  版本：1.1
//  说明：纯键盘操作，无图形界面；定时单位为分钟。
// ============================================================================

#include <windows.h>
#include <conio.h>

#include <chrono>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>

static const char* const AUTHOR = "作者：@我是电脑糕手";

// 睡眠 API（powrprof.dll）
extern "C" BOOL WINAPI SetSuspendState(BOOL Hibernate, BOOL ForceCritical,
                                       BOOL DisableWakeEvent);

// 最大定时时长：365 天，防止超大数值导致时间溢出
static constexpr double MAX_MINUTES = 525600.0;

// 输出作者信息
static void printAuthor()
{
    std::cout << AUTHOR << '\n';
}

// 移动光标到指定位置
static void gotoXY(short x, short y)
{
    COORD pos;
    pos.X = x;
    pos.Y = y;
    SetConsoleCursorPosition(GetStdHandle(STD_OUTPUT_HANDLE), pos);
}

// 清屏
static void clearScreen()
{
    system("cls");
}

// 初始化控制台（UTF-8 中文输出 + 标题栏作者信息）
static void initConsole()
{
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    SetConsoleTitleA("定时关机重启工具 - 作者：@我是电脑糕手");
}

// 分隔线
static void line()
{
    std::cout << "============================================================\n";
}

// 把秒数格式化为 HH:MM:SS
static std::string formatRemaining(long long seconds)
{
    if (seconds < 0)
    {
        seconds = 0;
    }
    const long long hour = seconds / 3600;
    const long long minute = (seconds % 3600) / 60;
    const long long second = seconds % 60;
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%02lld:%02lld:%02lld", hour, minute, second);
    return std::string(buffer);
}

// 格式化本地时间
static std::string formatLocalTime(const std::chrono::system_clock::time_point& tp)
{
    const std::time_t raw = std::chrono::system_clock::to_time_t(tp);
    std::tm local{};
    localtime_s(&local, &raw);
    char buffer[64];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &local);
    return std::string(buffer);
}

// 读取分钟数（支持小数，方便短时测试）
static bool readMinutes(double& minutes)
{
    std::cout << "请输入倒计时分钟数（大于 0，最大 525600 分钟 / 365 天，支持小数，例如 0.1 分钟 = 6 秒）：\n";
    std::cout << "> ";
    std::string input;
    if (!std::getline(std::cin, input))
    {
        return false;
    }
    try
    {
        std::size_t used = 0;
        const double value = std::stod(input, &used);
        while (used < input.size() &&
               std::isspace(static_cast<unsigned char>(input[used])))
        {
            ++used;
        }
        if (used != input.size() || !std::isfinite(value) || value <= 0.0)
        {
            std::cout << "输入无效！请输入大于 0 的数字（单位：分钟）。\n";
            return false;
        }
        if (value > MAX_MINUTES)
        {
            std::cout << "时间超出范围！最大支持 525600 分钟（365 天）。\n";
            return false;
        }
        minutes = value;
        return true;
    }
    catch (...)
    {
        std::cout << "输入无效！请输入大于 0 的数字（单位：分钟）。\n";
        return false;
    }
}

// 二次确认（Y / 回车确认，N / Esc 取消）
static bool askConfirm(const std::string& task, double minutes,
                       const std::string& planTime)
{
    std::cout << "\n------------------------------------------------------------\n";
    std::cout << "任务类型：" << task << '\n';
    std::cout << "倒计时  ：" << std::fixed << std::setprecision(2) << minutes << " 分钟\n";
    std::cout << "预计执行：" << planTime << '\n';
    std::cout << "------------------------------------------------------------\n";
    std::cout << "按 Y 或回车键确认；按 N 或 Esc 键取消：";
    const int key = _getch();
    if (key == 0 || key == 224)
    {
        _getch();
        return false;
    }
    std::cout << '\n';
    return (key == 'Y' || key == 'y' || key == '\r' || key == '\n');
}

// 获取关机 / 重启权限
static bool enableShutdownPrivilege()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(),
                          TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY,
                          &token))
    {
        return false;
    }

    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    BOOL ok = LookupPrivilegeValueA(nullptr, SE_SHUTDOWN_NAME,
                                    &privileges.Privileges[0].Luid);
    if (ok)
    {
        privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        ok = AdjustTokenPrivileges(token, FALSE, &privileges,
                                   sizeof(privileges), nullptr, nullptr);
        if (ok && GetLastError() != ERROR_SUCCESS)
        {
            ok = FALSE;
        }
    }
    CloseHandle(token);
    return ok != FALSE;
}

// 可执行的定时任务类型
enum class TaskAction
{
    Shutdown,
    Restart,
    Lock,
    Sleep
};

// 任务名称
static std::string taskName(TaskAction action)
{
    switch (action)
    {
    case TaskAction::Shutdown: return "关机";
    case TaskAction::Restart:  return "重启";
    case TaskAction::Lock:     return "锁定";
    case TaskAction::Sleep:    return "睡眠";
    }
    return "操作";
}

// 真正执行任务：关机 / 重启 / 锁定 / 睡眠
static bool executeAction(TaskAction action, DWORD& errorCode)
{
    BOOL ok = FALSE;

    if (action == TaskAction::Lock)
    {
        ok = LockWorkStation();
    }
    else if (action == TaskAction::Sleep)
    {
        if (!enableShutdownPrivilege())
        {
            errorCode = GetLastError();
            return false;
        }
        ok = SetSuspendState(FALSE, FALSE, FALSE);
    }
    else
    {
        if (!enableShutdownPrivilege())
        {
            errorCode = GetLastError();
            return false;
        }
        // dwTimeout=0：不显示任何关机对话框；lpMessage 传 NULL，避免对话框/消息文本异常
        // 标记为“计划内”关机，避免系统按“意外关机”处理而产生额外弹窗/延迟
        ok = InitiateSystemShutdownExA(
            nullptr,
            nullptr,
            0,
            TRUE,
            action == TaskAction::Restart ? TRUE : FALSE,
            SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_MINOR_OTHER | SHTDN_REASON_FLAG_PLANNED);
    }

    if (!ok)
    {
        errorCode = GetLastError();
    }
    return ok != FALSE;
}

// 中止系统已计划的关机 / 重启
// 使用专用 API AbortSystemShutdown：没有待执行的关机计划时绝不触发关机
static bool abortSystemShutdown(DWORD& errorCode)
{
    if (!enableShutdownPrivilege())
    {
        errorCode = GetLastError();
        return false;
    }
    const BOOL ok = AbortSystemShutdownA(nullptr);
    if (!ok)
    {
        errorCode = GetLastError();
    }
    return ok != FALSE;
}

// 显示 Windows 错误码
static void printError(DWORD errorCode, const std::string& action)
{
    std::cout << action << "失败！Windows 错误码：" << errorCode << '\n';
}

// 倒计时主流程
enum class CountResult
{
    Executed,
    Cancelled,
    Failed
};

static CountResult runCountdown(TaskAction action, double minutes)
{
    const std::string task = taskName(action);
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    // 使用整数秒，避免 duration_cast 到纳秒时溢出导致倒计时立即结束
    const auto totalSeconds = static_cast<long long>(std::llround(minutes * 60.0));
    const auto span = std::chrono::seconds(totalSeconds);
    const auto deadline = start + span;

    const auto planClock = std::chrono::system_clock::now() + span;

    clearScreen();
    line();
    std::cout << "                倒计时进行中：" << task << '\n';
    line();
    std::cout << "任务：    " << task << '\n';
    std::cout << "时长：    " << std::fixed << std::setprecision(2)
              << minutes << " 分钟\n";
    std::cout << "执行时间：" << formatLocalTime(planClock) << '\n';
    printAuthor();
    std::cout << "\n提示：倒计时期间按 C 键取消，按 Esc 键直接返回主菜单。\n";
    std::cout << "\n剩余时间：";

    CONSOLE_SCREEN_BUFFER_INFO info{};
    GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info);
    const short row = info.dwCursorPosition.Y;
    const short column = info.dwCursorPosition.X;

    long long lastShown = -1;
    for (;;)
    {
        const auto now = clock::now();
        if (now >= deadline)
        {
            break;
        }

        const auto left = std::chrono::duration_cast<std::chrono::seconds>(
            deadline - now).count();
        if (left != lastShown)
        {
            gotoXY(column, row);
            std::cout << formatRemaining(left) << "     ";
            lastShown = left;
        }

        if (_kbhit())
        {
            const int key = _getch();
            if (key == 0 || key == 224)
            {
                _getch();
            }
            else if (key == 'C' || key == 'c' || key == 27)
            {
                gotoXY(0, static_cast<short>(row + 2));
                std::cout << "倒计时已取消，电脑不会" << task << "。\n";
                return CountResult::Cancelled;
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    gotoXY(column, row);
    std::cout << "00:00:00     \n";
    std::cout << "时间到，正在执行" << task << "……\n";

    DWORD errorCode = 0;
    if (!executeAction(action, errorCode))
    {
        printError(errorCode, "执行" + task);
        return CountResult::Failed;
    }

    std::cout << "指令已发送给 Windows，" << task << "即将执行。\n";
    // 立即自行退出，避免被系统强制关闭控制台进程时触发运行时错误弹窗
    std::cout.flush();
    Sleep(200);
    ExitProcess(0);
    return CountResult::Executed;
}

// 使用说明 / 关于
static void showHelp()
{
    clearScreen();
    line();
    std::cout << "                使用说明 / 关于本程序\n";
    line();
    std::cout << "1. 本程序为纯键盘操作的控制台程序，无图形界面。\n";
    std::cout << "2. 在主菜单输入数字后按回车即可选择功能。\n";
    std::cout << "3. 定时单位固定为分钟，最大 525600 分钟（365 天），可输入小数（例如 0.1 分钟 = 6 秒）。\n";
    std::cout << "4. 倒计时过程中按 C 键或 Esc 键可随时取消，不会执行任何操作。\n";
    std::cout << "5. 定时锁定需要当前处于已登录的桌面会话；定时睡眠需要系统支持睡眠模式。\n";
    std::cout << "6. 请在确认关机/重启前保存好正在编辑的文件。\n";
    std::cout << "7. 若系统需要管理员权限，请右键程序选择“以管理员身份运行”。\n";
    printAuthor();
    line();
    std::cout << "程序名称：电脑倒计时关机重启工具\n";
    std::cout << "版本：1.1\n";
    std::cout << "\n按任意键返回主菜单……\n";
    _getch();
}

// MIT 开源许可
static void showLicense()
{
    clearScreen();
    line();
    std::cout << "                MIT开源许可\n";
    line();
    std::cout << "MIT License\n\n";
    std::cout << "Copyright (c) 2026 wsdngs3972\n\n";
    std::cout << "Permission is hereby granted, free of charge, to any person obtaining a copy\n";
    std::cout << "of this software and associated documentation files (the \"Software\"), to deal\n";
    std::cout << "in the Software without restriction, including without limitation the rights\n";
    std::cout << "to use, copy, modify, merge, publish, distribute, sublicense, and/or sell\n";
    std::cout << "copies of the Software, and to permit persons to whom the Software is\n";
    std::cout << "furnished to do so, subject to the following conditions:\n\n";
    std::cout << "The above copyright notice and this permission notice shall be included in all\n";
    std::cout << "copies or substantial portions of the Software.\n\n";
    std::cout << "THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR\n";
    std::cout << "IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,\n";
    std::cout << "FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE\n";
    std::cout << "AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER\n";
    std::cout << "LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,\n";
    std::cout << "OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE\n";
    std::cout << "SOFTWARE.\n";
    printAuthor();
    std::cout << "\n按任意键返回主菜单……\n";
    _getch();
}

// 打开官网（失败则复制网址到剪贴板）
static void showOfficialSite()
{
    clearScreen();
    line();
    std::cout << "                打开官网\n";
    line();

    const char* url = "https://www.workbuddy.link/p/GnqHLS7uEtsG6gG4ffdWUV";
    const HINSTANCE result = ShellExecuteA(nullptr, "open", url,
                                           nullptr, nullptr, SW_SHOWNORMAL);

    if (reinterpret_cast<INT_PTR>(result) > 32)
    {
        std::cout << "已调用系统默认浏览器打开官网。\n";
    }
    else
    {
        bool copied = false;
        if (OpenClipboard(nullptr))
        {
            EmptyClipboard();
            const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, std::strlen(url) + 1);
            if (memory != nullptr)
            {
                char* data = static_cast<char*>(GlobalLock(memory));
                if (data != nullptr)
                {
                    std::strcpy(data, url);
                    GlobalUnlock(memory);
                    copied = SetClipboardData(CF_TEXT, memory) != nullptr;
                }
                else
                {
                    GlobalFree(memory);
                }
            }
            CloseClipboard();
        }
        std::cout << "打开失败，官网地址如下";
        if (copied)
        {
            std::cout << "（已复制到剪贴板）";
        }
        else
        {
            std::cout << "（剪贴板复制失败，请手动复制）";
        }
        std::cout << "：\n" << url << '\n';
    }

    printAuthor();
    std::cout << "\n按任意键返回主菜单……\n";
    _getch();
}

// 主菜单
static void showMenu()
{
    clearScreen();
    line();
    std::cout << "        电脑倒计时关机 / 重启工具\n";
    line();
    std::cout << "  1. 定时关机\n";
    std::cout << "  2. 定时重启\n";
    std::cout << "  3. 定时锁定\n";
    std::cout << "  4. 定时睡眠\n";
    std::cout << "  5. 终止系统已计划的关机、重启、锁定、睡眠\n";
    std::cout << "  6. 使用说明 / 关于\n";
    std::cout << "  0. 退出程序\n";
    std::cout << "  a. MIT开源许可\n";
    std::cout << "  b. 打开官网\n";
    printAuthor();
    line();
}

// 程序入口
int main()
{
    initConsole();
    std::cout << "作者：@我是电脑糕手 为您服务。\n";
    std::this_thread::sleep_for(std::chrono::milliseconds(600));

    for (;;)
    {
        showMenu();
        std::cout << "请选择（输入数字后按回车）：";

        std::string choice;
        if (!std::getline(std::cin, choice))
        {
            break;
        }

        if (choice == "1" || choice == "2" || choice == "3" || choice == "4")
        {
            TaskAction action;
            if (choice == "1")
            {
                action = TaskAction::Shutdown;
            }
            else if (choice == "2")
            {
                action = TaskAction::Restart;
            }
            else if (choice == "3")
            {
                action = TaskAction::Lock;
            }
            else
            {
                action = TaskAction::Sleep;
            }
            const std::string task = taskName(action);

            clearScreen();
            line();
            std::cout << "                " << task << "设置\n";
            line();
            printAuthor();

            double minutes = 0.0;
            if (!readMinutes(minutes))
            {
                std::cout << "按回车键返回主菜单……\n";
                std::cin.get();
                continue;
            }

            const auto totalSeconds = static_cast<long long>(std::llround(minutes * 60.0));
            const auto span = std::chrono::seconds(totalSeconds);
            const std::string planTime = formatLocalTime(
                std::chrono::system_clock::now() + span);

            if (!askConfirm(task, minutes, planTime))
            {
                std::cout << "已取消，程序不会执行任何操作。\n";
                std::this_thread::sleep_for(std::chrono::milliseconds(900));
                continue;
            }

            runCountdown(action, minutes);
            std::cout << "\n按回车键返回主菜单……\n";
            std::cin.get();
        }
        else if (choice == "5")
        {
            clearScreen();
            line();
            std::cout << "                终止系统已计划的任务\n";
            line();

            DWORD errorCode = 0;
            if (abortSystemShutdown(errorCode))
            {
                std::cout << "已向系统发送中止指令。\n";
            }
            else
            {
                printError(errorCode, "中止系统关机/重启");
            }
            printAuthor();
            std::cout << "\n按回车键返回主菜单……\n";
            std::cin.get();
        }
        else if (choice == "6")
        {
            showHelp();
        }
        else if (choice == "a" || choice == "A")
        {
            showLicense();
        }
        else if (choice == "b" || choice == "B")
        {
            showOfficialSite();
        }
        else if (choice == "0" || choice == "exit" || choice == "Exit")
        {
            clearScreen();
            line();
            std::cout << "                感谢使用，再见！\n";
            line();
            printAuthor();
            std::this_thread::sleep_for(std::chrono::milliseconds(700));
            break;
        }
        else
        {
            std::cout << "无效选择，请输入 0 / 1 / 2 / 3 / 4 / 5 / 6 / a / b 后按回车。\n";
            std::this_thread::sleep_for(std::chrono::milliseconds(900));
        }
    }

    std::cout << "程序已退出。\n";
    return 0;
}
