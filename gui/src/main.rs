#![cfg_attr(
    all(not(debug_assertions), target_os = "windows"),
    windows_subsystem = "windows"
)]

mod app;
mod assets;
mod autostart;
mod components;
mod gamepad;
mod hotkeys;
mod i18n;
mod idle;
mod ipc;
mod multiframe_ui;
mod pages;
mod settings;
mod target_mode;
mod theme;
mod tray;
mod worker;

use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, mpsc};

use gpui::{
    App, AppContext, Bounds, Entity, QuitMode, SharedString, TitlebarOptions, WindowBounds, WindowDecorations,
    WindowOptions, px, size,
};

use crate::app::{DaemonState, MainView};
use crate::tray::{SystemTrayHandle, TrayAction};
use crate::worker::WorkerCommand;

fn open_main_window(cx: &mut App, daemon: Entity<DaemonState>) -> bool {
    let bounds = Bounds::centered(None, size(px(1060.0), px(740.0)), cx);
    let options = WindowOptions {
        window_bounds: Some(WindowBounds::Windowed(bounds)),
        titlebar: Some(TitlebarOptions {
            title: Some(SharedString::from("AsusDisplay")),
            appears_transparent: true,
            traffic_light_position: None,
        }),
        window_decorations: Some(WindowDecorations::Client),
        app_id: Some("asusdisplay".into()),
        icon: Some(Arc::new(assets::app_icon(128))),
        window_min_size: Some(size(px(820.0), px(540.0))),
        ..Default::default()
    };
    let daemon_for_sync = daemon.clone();
    match cx.open_window(options, |window, cx| {
        cx.new(|cx| MainView::new(daemon, window, cx))
    }) {
        Ok(win) => {
            daemon_for_sync.update(cx, |state, _| {
                state.sync_window_visible(true);
            });
            let daemon_on_close = daemon_for_sync.clone();
            let _ = win.update(cx, |_, window, cx| {
                window.on_window_should_close(cx, move |_, cx| {
                    daemon_on_close.update(cx, |state, _| {
                        state.sync_window_visible(false);
                    });
                    true
                });
            });
            cx.activate(true);
            true
        }
        Err(err) => {
            eprintln!("asusdisplay-gui: failed to open window: {err:#}");
            #[cfg(target_os = "linux")]
            eprintln!(
                "hint: check Vulkan/OpenGL drivers (e.g. mesa-vulkan-drivers). On Wayland issues try 'WAYLAND_DISPLAY= asusdisplay-gui', or in a VM try 'ZED_ALLOW_EMULATED_GPU=1'."
            );
            false
        }
    }
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.iter().any(|a| matches!(a.as_str(), "-h" | "--help")) {
        println!(
            "AsusDisplay {}\n\nUsage: asusdisplay-gui [OPTIONS]\n\nOptions:\n  --tray, --minimized     Start hidden in the system tray\n  -m, --monitor <INDEX>   Open on a specific monitor tab (0-based)\n  -p, --page <PAGE>       Open on a specific page (picture, color, gaming, oled-care, spatial, inputs, multiscreen, hotkeys, system, lightbar, proart, zenscreen, profiles, settings)\n  --all-vcp               Also show unsupported settings\n  -V, --version           Print version\n  -h, --help              Print help",
            env!("CARGO_PKG_VERSION")
        );
        return;
    }
    if args.iter().any(|a| matches!(a.as_str(), "-V" | "--version")) {
        println!("asusdisplay-gui {}", env!("CARGO_PKG_VERSION"));
        return;
    }

    let start_in_tray = args
        .iter()
        .any(|arg| matches!(arg.as_str(), "--tray" | "--minimized" | "--background"));
    let initial_monitor = args
        .iter()
        .skip_while(|a| a.as_str() != "--monitor" && a.as_str() != "-m")
        .nth(1)
        .and_then(|v| v.parse::<usize>().ok());
    let initial_page = args
        .iter()
        .skip_while(|a| a.as_str() != "--page" && a.as_str() != "-p")
        .nth(1)
        .cloned();

    // Always enforce single-instance IPC (even when started with --tray).
    if ipc::try_activate_existing(initial_monitor, initial_page.as_deref(), !start_in_tray) {
        return;
    }

    let initial_settings = settings::load();
    theme::set_active_theme(initial_settings.theme, asusdisplay::ProductLine::Unknown);

    let (worker_handle, worker_rx) = worker::spawn_worker(
        initial_settings.sleep_multiplier,
        initial_settings.auto_rotate,
        initial_settings.mode_sync,
        initial_settings.idle_dim_minutes,
        initial_settings.idle_dim_level,
        initial_settings.appsync_poll_ms,
        initial_settings.auto_check_updates,
    );
    let (tray_tx, tray_rx) = mpsc::channel::<TrayAction>();
    let tray_handle = SystemTrayHandle::spawn(tray_tx.clone());
    let hotkeys_cfg = asusdisplay::hotkeys_config::load_config(initial_settings.hotkeys_enabled);
    let hotkey_mgr = hotkeys::HotkeyManager::new(hotkeys_cfg.clone(), tray_tx.clone());
    let gamepad_mgr = gamepad::GamepadManager::new(hotkeys_cfg.gamepad_osd_enabled, tray_tx.clone());
    let target_mode_mgr = target_mode::TargetModeManager::new();
    let multiframe_mgr = multiframe_ui::MultiFrameHookManager::new(asusdisplay::multiframe::load_config());
    ipc::spawn_ipc_listener(tray_tx, worker_handle.clone());

    let (async_tray_tx, async_tray_rx) = async_channel::unbounded::<TrayAction>();
    let _ = std::thread::Builder::new()
        .name("asusdisplay-tray-bridge".into())
        .spawn(move || {
            while let Ok(act) = tray_rx.recv() {
                if async_tray_tx.try_send(act).is_err() {
                    break;
                }
            }
        });

    let startup_failed = Arc::new(AtomicBool::new(false));
    let startup_failed_inner = Arc::clone(&startup_failed);

    gpui_platform::application()
        .with_quit_mode(QuitMode::Explicit)
        .run(move |cx: &mut App| {
            let daemon = cx.new(|cx| {
                DaemonState::new(
                    worker_handle.clone(),
                    tray_handle,
                    hotkey_mgr,
                    hotkeys_cfg,
                    gamepad_mgr,
                    target_mode_mgr,
                    multiframe_mgr,
                    initial_settings,
                    !start_in_tray,
                    cx,
                )
            });

            if !start_in_tray && !open_main_window(cx, daemon.clone()) {
                startup_failed_inner.store(true, Ordering::Release);
                daemon.update(cx, |state, _| state.stop_background_managers());
                worker_handle.send(WorkerCommand::Shutdown);
                ipc::cleanup_ipc_file();
                cx.quit();
                return;
            }

            let worker_daemon = daemon.clone();
            cx.spawn(async move |cx: &mut gpui::AsyncApp| {
                while let Ok(first_ev) = worker_rx.recv().await {
                    let mut batch = vec![first_ev];
                    while let Ok(ev) = worker_rx.try_recv() {
                        batch.push(ev);
                    }
                    cx.update(|cx: &mut App| {
                        worker_daemon.update(cx, |state, cx| {
                            for ev in batch {
                                state.handle_worker_event(ev, cx);
                            }
                        });
                    });
                }
            })
            .detach();

            let tray_daemon = daemon.clone();
            let shutdown_worker = worker_handle.clone();
            cx.spawn(async move |cx: &mut gpui::AsyncApp| {
                while let Ok(first_act) = async_tray_rx.recv().await {
                    let mut batch = vec![first_act];
                    while let Ok(act) = async_tray_rx.try_recv() {
                        batch.push(act);
                    }
                    let should_quit = cx.update(|cx: &mut App| {
                        for action in batch {
                            match action {
                                TrayAction::ToggleWindow => {
                                    if let Some(win) = cx.windows().first().copied() {
                                        let _ = win.update(cx, |_, window, _| {
                                            window.remove_window();
                                        });
                                        tray_daemon.update(cx, |state, _| {
                                            state.sync_window_visible(false);
                                        });
                                    } else {
                                        open_main_window(cx, tray_daemon.clone());
                                    }
                                }
                                TrayAction::ShowWindow { monitor, page } => {
                                    if monitor.is_some() || page.is_some() {
                                        tray_daemon.update(cx, |state, cx| {
                                            if let Some(idx) = monitor {
                                                state.handle_tray_action(TrayAction::SelectMonitor(idx), cx);
                                            }
                                            if let Some(p) = page {
                                                state.request_page(&p, cx);
                                            }
                                        });
                                    }
                                    if let Some(win) = cx.windows().first().copied() {
                                        let _ = win.update(cx, |_, window, cx| {
                                            window.activate();
                                            cx.activate(true);
                                        });
                                        tray_daemon.update(cx, |state, _| {
                                            state.sync_window_visible(true);
                                        });
                                    } else {
                                        open_main_window(cx, tray_daemon.clone());
                                    }
                                }
                                TrayAction::Quit => {
                                    tray_daemon.update(cx, |state, _| state.stop_background_managers());
                                    shutdown_worker.send(WorkerCommand::Shutdown);
                                    ipc::cleanup_ipc_file();
                                    cx.quit();
                                    return true;
                                }
                                other => {
                                    tray_daemon.update(cx, |state, cx| {
                                        state.handle_tray_action(other, cx);
                                    });
                                }
                            }
                        }
                        false
                    });

                    if should_quit {
                        break;
                    }
                }
            })
            .detach();
        });

    if startup_failed.load(Ordering::Acquire) {
        std::process::exit(1);
    }
}
