/// @file tmc_kernel_main.cpp
/// @brief Консольная точка входа счётных ядер `tmc_rth` и `tmc_rtx`: файл -> расчёт -> файл.
///
/// Один файл на оба ядра: заголовки находятся в каталоге своего ядра, различия задают
/// макросы `TMC_KERNEL_MODE` ("H"/"X") и `TMC_KERNEL_EXE` из CMake. Имя задания `.tpl` — довод
/// командной строки; имена выходных файлов берутся из раздела `#OUTPUT`, файлы пишутся рядом
/// с заданием. Цикл повторяет `CPlanRT_HDoc::RunAll()` и `RunAll1()` Windows-версии без окон:
/// замер времени (`-Time`), те же сообщения и те же коды завершения. Математики здесь нет.
/// @see https://www.tamic.ru/docs/platforms/linux-cli.html

#include <tmcrthrectnode.h>    // CTmcRTHRectNode — вычислительный класс ядра
#include <pl_iofor.h>          // TMC_EXIT_*, ConsolePrint

#include "taskreport.h"        // проверка всего задания до расчёта
#include "tmc_about.h"

#include <cerrno>
#include <climits>
#include <clocale>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>

#include <unistd.h>

/// Подробность хода расчёта: 0 — тихо (`-q`), 1 — обычный, 2 — подробный (`--verbose`).
int g_nTmcTraceLevel = 1;

namespace {

/// Признак остановки: выставляется обработчиком сигнала.
volatile std::sig_atomic_t g_bStop = 0;
/// Ядро, которому обработчик сигнала передаёт остановку; `nullptr` — расчёт не идёт.
CTmcRTHRectNode *g_pNode = nullptr;
/// Текущий шаг задания: для сообщений об исключениях.
int nStep = 1;

/// @brief Обработчик Ctrl+C и `kill`: останавливает расчёт, как кнопка «Стоп» в окне; итог — код 3.
/// Номер сигнала не используется.
extern "C" void OnStopSignal( int )
{
    g_bStop = 1;
    if( g_pNode ) g_pNode->Stop();
}

/// @brief Проверяет ключ: «-имя» или «--имя» без учёта регистра (как `/Time`, `/GPU` в Windows).
/// @param[in] arg довод командной строки
/// @param[in] name имя ключа без дефиса
/// @return true — довод и есть этот ключ.
bool IsKey( const char *arg, const char *name )
{
    if( arg[0] != '-' ) return false;
    const char *k = ( arg[1] == '-' ) ? arg + 2 : arg + 1;
    return strcasecmp( k, name ) == 0;
}

/// @brief Проверяет ключ видеокарты: `-GPU`, `-GPU:n`, `-GPU=n`.
/// @param[in] arg довод командной строки
/// @return true — ключ видеокарты; выбор карты делает ядро (`tmcgpuh.h`, `tmcgpux.h`).
bool IsGpuKey( const char *arg )
{
    if( arg[0] != '-' ) return false;
    const char *k = ( arg[1] == '-' ) ? arg + 2 : arg + 1;
    if( strncasecmp( k, "GPU", 3 ) != 0 ) return false;
    return k[3] == '\0' || k[3] == ':' || k[3] == '=';
}

/// @brief Печатает справку на выбранном языке.
/// @param[in] exe имя программы
void PrintUsage( const char *exe )
{
    const bool ru = TmcRussian();
    if( ru )
        std::printf(
            "Запуск:  %s [ключи] <задание.tpl>\n"
            "\n"
            "  <задание.tpl>  файл задания TMC. Выходные файлы (имена — в разделе\n"
            "                 #OUTPUT задания) пишутся рядом с заданием.\n"
            "\n"
            "Ключи (регистр не важен):\n"
            "  -Time         отчёт о времени расчёта <задание>.timing_%s_linux64.txt\n"
            "  -GPU, -GPU:n  считать на видеокарте n (OpenCL, двойная точность; n с 0);\n"
            "                то же — переменная TMC_GPU=n+1\n"
            "  -CPU          считать на процессоре (сильнее -GPU и TMC_GPU)\n"
            "  -DN           после расчёта записать диаграммы направленности (если они\n"
            "                заданы в задании); то же — переменная TMC_AUTO_DN=1\n"
            "  -q, --quiet   не выводить ход расчёта (строку состояния)\n"
            "  --verbose     выводить ход расчёта целиком, каждую строку\n"
            "  --about, -v, --version   о программе\n"
            "  --manual      открыть руководство пользователя\n"
            "  --lang=ru|en  язык сообщений (запоминается; общий с версией с окнами)\n"
            "  -h, --help    эта справка\n"
            "\n"
            "Код завершения: 0 — все шаги посчитаны, 1 — ошибка задания,\n"
            "                2 — ошибка расчёта, 3 — расчёт остановлен (Ctrl+C).\n",
            exe, TMC_KERNEL_MODE );
    else
        std::printf(
            "Usage:  %s [keys] <task.tpl>\n"
            "\n"
            "  <task.tpl>     TMC task file. Output files (named in the #OUTPUT section\n"
            "                 of the task) are written next to the task.\n"
            "\n"
            "Keys (case does not matter):\n"
            "  -Time         calculation time report <task>.timing_%s_linux64.txt\n"
            "  -GPU, -GPU:n  calculate on video card n (OpenCL, double precision; n from 0);\n"
            "                the same: environment variable TMC_GPU=n+1\n"
            "  -CPU          calculate on the CPU (stronger than -GPU and TMC_GPU)\n"
            "  -DN           write the directional pattern files after the calculation\n"
            "                (if the task defines them); the same: TMC_AUTO_DN=1\n"
            "  -q, --quiet   do not print the calculation progress (status line)\n"
            "  --verbose     print the whole progress, every line\n"
            "  --about, -v, --version   about the program\n"
            "  --manual      open the user manual\n"
            "  --lang=ru|en  message language (remembered; shared with the windowed version)\n"
            "  -h, --help    this help\n"
            "\n"
            "Exit code: 0 - all steps are calculated, 1 - error in the task,\n"
            "           2 - error during the calculation, 3 - stopped (Ctrl+C).\n",
            exe, TMC_KERNEL_MODE );
}

/// @brief Полный путь к заданию: каталог задания нужен ядру для вложенных файлов (`#include`,
///        распределения `.eps`) и выходных файлов, как `GetPathName()` в Windows.
/// @param[in] path путь из командной строки
/// @return Полный путь; если его нельзя получить — путь как есть.
std::string FullPath( const char *path )
{
    char buf[PATH_MAX];
    if( ::realpath( path, buf ) ) return std::string( buf );
    return std::string( path );
}

/// @brief Все шаги задания по порядку: то же, что `CPlanRT_HDoc::RunAll1()` Windows-версии.
///
/// Задание проверяется целиком до расчёта: все ошибки печатаются сразу, с местом в файле и советом.
/// Шаг с ошибкой в задании пропускается, остальные считаются, в конце — код 1. Ошибка расчёта шага
/// тоже не прерывает свип: S-матрица шага в `.s` нулевая, в конце — перечень первых 10 таких шагов и код 2.
/// @param[in,out] cRectNode счётное ядро
/// @param[in] csPath полный путь к заданию
void RunAll1( CTmcRTHRectNode &cRectNode, const CString &csPath )
{
    CString csBuf;
    int i, n;
    int nErrStep = 0;           // шаги, посчитанные с ошибкой
    int nSkip = 0;              // шаги с ошибкой в задании: пропускаются, остальные считаются
    CString csSkip;
    nStep = 1;
    CString csErrFirst, csErrSteps;

    SetRunWarning( "" );        // предупреждения этого расчёта

    __int64 qTmPr = TmcTimingNow();                                 // TIMING
    n = cRectNode.GetNStepMax( csPath ) + 1;
    const int nTaskErr = TmcReportTaskErrors( csPath, nStep );
    cRectNode.GetTiming().qRunPrepr += TmcTimingNow() - qTmPr;      // TIMING

    // ошибка препроцессора или нет #STEP в .tpl — считать нечего
    if( cRectNode.IsError() )
    {
        if( nTaskErr == 0 ) ConsolePrint( "ERROR in .tpl: %s", (LPCTSTR)cRectNode.GetErrorMessage() );
        SetRunExitCode( TMC_EXIT_TPL_ERROR );
        return;
    };
    if( n - 1 < nStep )
    {
        ConsolePrint( "ERROR in .tpl: no #STEP to calculate (steps found: %d)", n - 1 );
        SetRunExitCode( TMC_EXIT_TPL_ERROR );
        return;
    };
    ConsolePrint( "Steps: %d", n - 1 );

    for( i = nStep; i < n; i++ )
    {
        nStep = i;

        if( g_bStop )
        {
            ConsolePrint( "STOPPED before step %d of %d", nStep, n - 1 );
            SetRunExitCode( TMC_EXIT_ABORTED );
            return;
        };
        cRectNode.ReadData( csPath, nStep );
        if( cRectNode.IsError() )
        {
            // Нули в .s — как при ошибке расчёта; код 1 — в конце.
            if( !TmcTaskStepHasError( nStep ) )
                ConsolePrint( "ERROR in .tpl (step %d of %d): %s", nStep, n - 1, (LPCTSTR)cRectNode.GetErrorMessage() );
            const int nZero = cRectNode.PutSmatrixZeroSkipped();
            ConsolePrint( "Step %d of %d: SKIPPED because of the error in .tpl%s", nStep, n - 1,
                ( nZero > 0 ) ? " - the S-matrix of this step is zeros in the .s" :
                ( ( nZero < 0 ) ? " - zeros could not be written to the .s" : "" ) );
            if( nSkip < 10 )
            {
                CString csS;
                csS.Format( "%s%d", ( nSkip > 0 ) ? ", " : "", nStep );
                csSkip += csS;
            };
            nSkip++;
            continue;
        };

        ConsolePrint( "Step %d of %d: start", nStep, n - 1 );

        if( g_bStop )
        {
            ConsolePrint( "STOPPED at step %d of %d", nStep, n - 1 );
            SetRunExitCode( TMC_EXIT_ABORTED );
            return;
        };
        cRectNode.RunStep();
        if( cRectNode.IsError() )
        {
            // Свип не обрывается: S-матрица этого шага в .s нулевая, сообщение
            // идёт в консоль и в ход расчёта, считается следующий шаг; в конце код 2.
            const int nZero = cRectNode.GetOutput()->PutSmatrixZero( cRectNode.GetTopology().GetBlockList() );
            const double rFreq = cRectNode.GetParam().rFreq / cRectNode.GetParam().rFreqUnit;
            const char *pszUnit = (LPCTSTR)cRectNode.GetParam().csFreqUnit;
            ConsolePrint( "ERROR in calculation (step %d of %d, %lg %s): %s%s", nStep, n - 1,
                rFreq, pszUnit, (LPCTSTR)cRectNode.GetErrorMessage(),
                ( nZero > 0 ) ? " - the S-matrix of this step is zeros in the .s" :
                ( ( nZero < 0 ) ? " - zeros could not be written to the .s" : "" ) );
            csBuf.Format( "Error at step %d (%lg %s): %s", nStep, rFreq, pszUnit,
                (LPCTSTR)cRectNode.GetErrorMessage() );
            PutTrace( csBuf );
            if( nErrStep == 0 ) csErrFirst = csBuf;
            if( nErrStep < 10 )
            {
                CString csS;
                csS.Format( "%s%d (%lg %s)", ( nErrStep > 0 ) ? ", " : "", nStep, rFreq, pszUnit );
                csErrSteps += csS;
            };
            nErrStep++;
            if( g_bStop )
            {
                ConsolePrint( "STOPPED at step %d of %d", nStep, n - 1 );
                SetRunExitCode( TMC_EXIT_ABORTED );
                return;
            };
            continue;
        };
        if( g_bStop )
        {
            ConsolePrint( "STOPPED at step %d of %d", nStep, n - 1 );
            SetRunExitCode( TMC_EXIT_ABORTED );
            return;
        };

        ConsolePrint( "Step %d of %d: done", nStep, n - 1 );
    };

    // Итог: шаги с ошибкой в задании пропущены — код 1, сколько посчитано и какие нет.
    if( nSkip > 0 )
    {
        csBuf.Format( "Calculated %d of %d steps, skipped because of errors in the task: %s%s",
            n - 1 - nSkip - nErrStep, n - 1, (LPCTSTR)csSkip, ( nSkip > 10 ) ? ", ..." : "" );
        if( nErrStep > 0 )
        {
            CString csS;
            csS.Format( "; errors in the calculation: %s%s", (LPCTSTR)csErrSteps, ( nErrStep > 10 ) ? ", ..." : "" );
            csBuf += csS;
        };
        ConsolePrint( "%s", (LPCTSTR)csBuf );
        PutTrace( csBuf );
        SetRunExitCode( TMC_EXIT_TPL_ERROR );
        return;
    };
    // Итог: были шаги с ошибкой — код 2 и перечень первых 10 таких шагов; иначе код 0.
    if( nErrStep > 0 )
    {
        csBuf.Format( "Calculated with errors at %d step(s): %s%s - the S-matrix there is zeros. First: %s",
            nErrStep, (LPCTSTR)csErrSteps, ( nErrStep > 10 ) ? ", ..." : "", (LPCTSTR)csErrFirst );
        ConsolePrint( "%s", (LPCTSTR)csBuf );
        PutTrace( csBuf );
        SetRunExitCode( TMC_EXIT_CALC_ERROR );
        return;
    };
    if( GetRunWarning()[0] != '\0' ) PutTrace( GetRunWarning() );   // предупреждение ещё раз в конце
    SetRunExitCode( TMC_EXIT_OK );
}

/// @brief Ключ Windows-версии через косую черту (`/Arb`, `/GPU:0`) превращает в ключ через дефис.
///
/// В Linux с `/` начинается и полный путь к заданию, поэтому довод считается ключом, только если
/// он целиком совпадает с ключом ядра и файла с таким именем нет — как в версии с окнами.
/// @param[in,out] a довод командной строки
void SlashKeyToDash( char *a )
{
    if( a[0] != '/' || ::access( a, F_OK ) == 0 ) return;
    a[0] = '-';
    if( IsKey( a, "Ar" ) || IsKey( a, "Arb" ) || IsKey( a, "d" ) || IsKey( a, "Time" ) ||
        IsKey( a, "CPU" ) || IsGpuKey( a ) ) return;
    a[0] = '/';
}

} // namespace

/// @brief Точка входа: язык, ключи, проверка задания, расчёт, отчёт о времени, код завершения.
/// @param[in] argc число доводов
/// @param[in] argv задание `.tpl` и ключи (см. `PrintUsage`)
/// @return 0 — все шаги посчитаны, 1 — ошибка задания, 2 — ошибка расчёта, 3 — расчёт остановлен.
int main( int argc, char **argv )
{
    // Числа в файлах TMC пишутся и читаются только с ТОЧКОЙ — так их создаёт
    // Windows-версия, и так их ждут все sscanf("%lg") в перенесённом коде.
    // Закрепляем числовую локаль явно, чтобы окружение (русская локаль —
    // запятая) не повлияло на выходные файлы.
    std::setlocale( LC_NUMERIC, "C" );

    for( int i = 1; i < argc; i++ ) SlashKeyToDash( argv[i] );

    const char *exe = TMC_KERNEL_EXE;
    const char *pszTask = nullptr;
    bool bTime = false;

    // Язык сообщений (общий выбор с версией с интерфейсом). Спросить можно только
    // в справочных командах, запущенных из терминала, — расчёт и скрипты ничего
    // не спрашивают.
    const char *pszLang = nullptr;
    bool bInfo = ( argc < 2 );
    for( int i = 1; i < argc; i++ )
    {
        const char *a = argv[i];
        if( std::strncmp( a, "--lang=", 7 ) == 0 ) pszLang = a + 7;
        else if( std::strncmp( a, "-lang=", 6 ) == 0 ) pszLang = a + 6;
        if( IsKey( a, "h" ) || IsKey( a, "help" ) || std::strcmp( a, "-?" ) == 0 ||
            IsKey( a, "about" ) || IsKey( a, "version" ) || std::strcmp( a, "-v" ) == 0 ||
            IsKey( a, "manual" ) )
            bInfo = true;
    }
    if( !TmcInitLanguage( pszLang, bInfo ) )
    {
        std::fprintf( stderr, "%s: --lang=ru | en | system\n", exe );
        return TMC_EXIT_TPL_ERROR;
    }

    for( int i = 1; i < argc; i++ )
    {
        const char *a = argv[i];
        if( std::strncmp( a, "--lang=", 7 ) == 0 || std::strncmp( a, "-lang=", 6 ) == 0 )
        {
            if( argc == 2 )                       // только смена языка
            {
                std::printf( TmcRussian() ? "Язык сообщений: русский\n" : "Message language: English\n" );
                return 0;
            }
            continue;
        }
        if( IsKey( a, "h" ) || IsKey( a, "help" ) || std::strcmp( a, "-?" ) == 0 )
        {
            PrintUsage( exe );
            return 0;
        }
        if( IsKey( a, "about" ) || IsKey( a, "version" ) || std::strcmp( a, "-v" ) == 0 )
        {
            TmcPrintAbout();
            return 0;
        }
        if( IsKey( a, "manual" ) )
            return TmcOpenManual();
        if( IsKey( a, "Time" ) )                  { bTime = true; continue; }
        if( IsKey( a, "DN" ) )                    { ::setenv( "TMC_AUTO_DN", "1", 1 ); continue; }
        if( IsKey( a, "q" ) || IsKey( a, "quiet" ) ) { g_nTmcTraceLevel = 0; continue; }
        if( IsKey( a, "verbose" ) )               { g_nTmcTraceLevel = 2; continue; }
        // Видеокарту выбирает само ядро по командной строке процесса.
        if( IsGpuKey( a ) || IsKey( a, "CPU" ) )  continue;
        // Ключи пакетного режима Windows-версии: консольная версия всегда так работает.
        // -d (демонстрация) там показывает поле в FieldView — окон здесь нет, остаётся пакетный счёт.
        if( IsKey( a, "Ar" ) || IsKey( a, "Arb" ) || IsKey( a, "d" ) ) continue;
        if( a[0] == '-' && a[1] != '\0' )
        {
            std::fprintf( stderr, TmcRussian() ? "%s: неизвестный ключ %s (справка: %s --help)\n"
                                               : "%s: unknown key %s (help: %s --help)\n",
                          exe, a, exe );
            return TMC_EXIT_TPL_ERROR;
        }
        if( pszTask )
        {
            std::fprintf( stderr, TmcRussian() ? "%s: задание можно указать только одно\n"
                                               : "%s: only one task file can be given\n", exe );
            return TMC_EXIT_TPL_ERROR;
        }
        pszTask = a;
    }

    // Как пакетный запуск /Arb Windows-версии: задание обязательно и должно быть.
    if( !pszTask )
    {
        PrintUsage( exe );
        ConsolePrint( "ERROR: no .tpl file in the command line" );
        SetRunExitCode( TMC_EXIT_TPL_ERROR );
        ConsoleReportResult();
        return GetRunExitCode();
    }
    if( FILE *fin = std::fopen( pszTask, "rb" ) )
    {
        std::fclose( fin );
    }
    else
    {
        ConsolePrint( "ERROR: can't open file %s", pszTask );
        SetRunExitCode( TMC_EXIT_TPL_ERROR );
        ConsoleReportResult();
        return GetRunExitCode();
    }

    const std::string full = FullPath( pszTask );
    const CString csPath( full.c_str() );
    ConsolePrint( "File: %s", pszTask );

    struct sigaction sa;
    std::memset( &sa, 0, sizeof( sa ) );
    sa.sa_handler = OnStopSignal;
    sigemptyset( &sa.sa_mask );
    ::sigaction( SIGINT, &sa, nullptr );
    ::sigaction( SIGTERM, &sa, nullptr );

    // Тело CPlanRT_HDoc::RunAll(): замер всего расчёта, исключения — код 2.
    // До конца расчёта стоит код «остановлено», как в пакетном режиме Windows-версии.
    SetRunExitCode( TMC_EXIT_ABORTED );
    static CTmcRTHRectNode cRectNode;   // большой объект — не на стеке
    g_pNode = &cRectNode;
    cRectNode.GetTiming().BeginRunAll();
    try
    {
        RunAll1( cRectNode, csPath );
    }
    catch( std::bad_alloc & )
    {
        ConsolePrint( "ERROR in calculation (step %d): not enough memory", nStep );
        PutTrace( "Error: not enough memory" );
        SetRunExitCode( TMC_EXIT_CALC_ERROR );
    }
    catch( ... )
    {
        ConsolePrint( "ERROR in calculation (step %d): unknown exception", nStep );
        PutTrace( "Error: exception in calculation" );
        SetRunExitCode( TMC_EXIT_CALC_ERROR );
    };
    cRectNode.GetTiming().EndRunAll();
    if( bTime )
    {
        const CString csReport = cRectNode.GetTiming().DefaultReportName();
        if( cRectNode.GetTiming().SaveReport( csReport ) )
            ConsolePrint( "Time report: %s", (LPCTSTR)csReport );
        else
            ConsolePrint( "WARNING: can't write the time report %s", (LPCTSTR)csReport );
    }
    g_pNode = nullptr;

    ConsoleReportResult();
    g_nTmcTraceLevel = 0;               // ход расчёта закончен: после итога строка состояния не выводится
    return GetRunExitCode();
}
