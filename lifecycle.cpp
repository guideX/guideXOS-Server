#include "lifecycle.h"
#include <string>
#include "allocator.h"
#include "scheduler.h"
#include "logger.h"
#include "ipc_bus.h"
#include "desktop_service.h"
#include "console_service.h"
#include "compositor.h"
#include "gui_protocol.h"
#include "process.h"
#include "notification_manager.h"
#include "firewall.h"
#include "module_manager.h"
#include "compositor_stop_contract.h"
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
#include "navigator.h"
#endif

namespace gxos {
    static LifecycleState g_state;

    LifecycleState& Lifecycle::state(){ return g_state; }

    const char* Lifecycle::phaseName(Phase phase){
        switch(phase){
        case Phase::ColdStart: return "ColdStart";
        case Phase::PlatformDiscovery: return "PlatformDiscovery";
        case Phase::MemoryReady: return "MemoryReady";
        case Phase::SchedulerReady: return "SchedulerReady";
        case Phase::IpcReady: return "IpcReady";
        case Phase::DesktopStateReady: return "DesktopStateReady";
        case Phase::ServicesReady: return "ServicesReady";
        case Phase::Interactive: return "Interactive";
        case Phase::ShuttingDown: return "ShuttingDown";
        case Phase::Stopped: return "Stopped";
        }
        return "Unknown";
    }

    void Lifecycle::setPhase(Phase phase){
        g_state.phase = phase;
        Logger::write(LogLevel::Info, std::string("[lifecycle] phase -> ") + phaseName(phase));
    }

    void Lifecycle::ensureIpcChannels(){
        // Create well-known channels up-front to avoid implicit creation races
        ipc::Bus::ensure("gui.input");
        ipc::Bus::ensure("gui.output");
        ipc::Bus::ensure("console.input");
        ipc::Bus::ensure("console.output");
    }

    void Lifecycle::bootstrap(){
        if(g_state.phase != Phase::ColdStart) return;
        setPhase(Phase::PlatformDiscovery);
        g_state.platform = queryPlatform();

        setPhase(Phase::MemoryReady);
        // Allocate a deterministic heap sized from platform discovery (fallback to 512MiB if absent)
        uint64_t heapBytes = g_state.platform.totalMemBytes ? g_state.platform.totalMemBytes : 512ull * 1024 * 1024;
        Allocator::init(heapBytes);
        g_state.allocatorReady = true;

        setPhase(Phase::SchedulerReady);
        // Use a single worker for deterministic ordering; this avoids hidden fairness/preemption assumptions
        Scheduler::init(1);
        g_state.schedulerReady = true;

        setPhase(Phase::IpcReady);
        ensureIpcChannels();
        g_state.ipcReady = true;

        setPhase(Phase::DesktopStateReady);
        gui::DesktopService::LoadState();
        gui::NotificationManager::Initialize();
        Firewall::Initialize();
        ModuleManager::InitializeBuiltins();
        g_state.desktopStateLoaded = true;

        setPhase(Phase::ServicesReady);
    }

    uint64_t Lifecycle::ensureCompositor(){
        if(g_state.compositorPid!=0) return g_state.compositorPid;
        setPhase(Phase::ServicesReady);
        g_state.compositorPid = gui::Compositor::start();
        Logger::write(LogLevel::Info, "[lifecycle] compositor pid=" + std::to_string(g_state.compositorPid));
        return g_state.compositorPid;
    }

    uint64_t Lifecycle::ensureConsole(){
        if(g_state.consolePid!=0) return g_state.consolePid;
        setPhase(Phase::ServicesReady);
        g_state.consolePid = svc::ConsoleService::start();
        Logger::write(LogLevel::Info, "[lifecycle] console pid=" + std::to_string(g_state.consolePid));
        return g_state.consolePid;
    }

    void Lifecycle::markInteractive(){
        if(g_state.phase != Phase::Interactive){
            setPhase(Phase::Interactive);
        }
    }

    void Lifecycle::stopCompositor(){
        if(g_state.compositorPid==0) return;
        const auto requestStop = [] {
            // The compositor interprets MT_Ping with "bye" as shutdown.
            ipc::Message message;
            message.type = (uint32_t)gui::MsgType::MT_Ping;
            message.data.assign({'b','y','e'});
            ipc::Bus::publish("gui.input", std::move(message), false);
        };

        // ProcessTable::spawn detaches this worker. A timed wait expiring
        // does not stop it, so keep teardown behind the finished signal.
        bool requestedOnce = false;
        auto boundedStopRequest = [&] {
            if (requestedOnce) {
                Logger::write(LogLevel::Warn,
                    "[lifecycle] compositor stop is still pending; retrying the stop request");
            }
            requestStop();
            requestedOnce = true;
        };
        const int compositorExitCode = gxos::detail::stopAndWaitForWorkerCompletion(
            boundedStopRequest,
            [&](std::uint64_t timeoutMs, int* exitCodeOut) {
                return ProcessTable::wait(g_state.compositorPid,
                    timeoutMs, exitCodeOut);
            }, 2000);

        if (compositorExitCode == 0) {
            Logger::write(LogLevel::Info,
                "[lifecycle] compositor worker finished (exitCode=0)");
        } else {
            Logger::write(LogLevel::Error,
                "[lifecycle] compositor worker finished with exitCode=" +
                    std::to_string(compositorExitCode));
        }
        ProcessTable::terminate(g_state.compositorPid);
        g_state.compositorPid = 0;
    }

    void Lifecycle::shutdown(){
        if(g_state.phase == Phase::Stopped) return;
        setPhase(Phase::ShuttingDown);
        stopCompositor();
#if defined(_WIN32) && !defined(GXOS_BARE_METAL)
        // The compositor has stopped dispatching Navigator messages. Close the
        // hosted JS entry gate before CRT teardown can destroy the static realm.
        if (!apps::Navigator::quiesceHostedJavaScriptRuntime()) {
            Logger::write(LogLevel::Error,
                "[lifecycle] Navigator runtime remained active during shutdown");
            return;
        }
#endif
        if(g_state.consolePid!=0){
            Logger::write(LogLevel::Info, "[lifecycle] console stop is SHADOWED (no teardown hook yet)");
            g_state.consolePid = 0;
        }
        if(g_state.schedulerReady){
            Scheduler::shutdown();
            g_state.schedulerReady = false;
        }
        g_state.allocatorReady = false;
        setPhase(Phase::Stopped);
    }
}
