// Secondary · GPUI 单页原型（性能监测页）
// 目的：与 C++/Win32 原生版做同口径对比（exe 体积、工作集、私有内存、线程数、启动耗时、观感）。
// 说明：本原型只做界面与每秒一次的模拟数据刷新，不接 PDH/NVML；测量的是「GPUI 渲染这一页」的固定成本。

use std::time::Duration;

use gpui::{
    App, Bounds, Context, FontWeight, PathBuilder, Render, SharedString, Task, TitlebarOptions,
    Window, WindowBounds, WindowOptions, canvas, div, point, prelude::*, px, quad, rgb, rgba,
    size,
};
use gpui_platform::application;

const CANVAS: u32 = 0x111B29;
const LINE: u32 = 0x425365;
const TEXT: u32 = 0xEFF4F7;
const MUTED: u32 = 0xBDCDD6;
const ACCENT: u32 = 0x65DCEC;
const GRID: u32 = 0x1F2E40;
const SURFACE: u32 = 0x223041C9; // 0xC9 透明度的 #223041，叠在画布上
const RAIL_BTN: u32 = 0xFFFFFF16; // GPUI 的 rgba() 是 0xRRGGBBAA，与原生版 ARGB 相反

fn surface() -> gpui::Rgba {
    rgba(SURFACE)
}

fn bold() -> FontWeight {
    FontWeight::BOLD
}

struct Proto {
    cpu: f32,
    gpu: f32,
    mem: f32,
    mem_used: f32,
    mem_total: f32,
    cpu_temp: f32,
    gpu_temp: f32,
    disk_r: f32,
    disk_w: f32,
    net_d: f32,
    net_u: f32,
    h_cpu: Vec<f32>,
    h_gpu: Vec<f32>,
    h_temp: Vec<f32>,
    seed: u32,
    _task: Task<()>,
}

impl Proto {
    fn new(cx: &mut Context<Self>) -> Self {
        let mut p = Proto {
            cpu: 18.0,
            gpu: 9.0,
            mem: 47.0,
            mem_used: 15.2,
            mem_total: 32.0,
            cpu_temp: 52.0,
            gpu_temp: 44.0,
            disk_r: 1.4,
            disk_w: 0.6,
            net_d: 0.32,
            net_u: 0.08,
            h_cpu: Vec::new(),
            h_gpu: Vec::new(),
            h_temp: Vec::new(),
            seed: 0x1234_5678,
            _task: Task::ready(()),
        };
        for _ in 0..60 {
            p.step();
            p.h_cpu.push(p.cpu);
            p.h_gpu.push(p.gpu);
            p.h_temp.push(p.gpu_temp);
        }
        p._task = cx.spawn(async move |this, cx| {
            loop {
                cx.background_executor().timer(Duration::from_secs(1)).await;
                if this
                    .update(cx, |this, cx| {
                        this.step();
                        this.h_cpu.push(this.cpu);
                        this.h_gpu.push(this.gpu);
                        this.h_temp.push(this.gpu_temp);
                        let n = this.h_cpu.len();
                        if n > 60 {
                            this.h_cpu.drain(0..n - 60);
                            this.h_gpu.drain(0..n - 60);
                            this.h_temp.drain(0..n - 60);
                        }
                        cx.notify();
                    })
                    .is_err()
                {
                    break;
                }
            }
        });
        p
    }

    fn rand(&mut self) -> f32 {
        self.seed = self.seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        ((self.seed >> 8) & 0xFFFF) as f32 / 65535.0
    }

    fn drift(&mut self, v: f32, lo: f32, hi: f32, amp: f32) -> f32 {
        let r = self.rand() - 0.5;
        (v + r * amp).clamp(lo, hi)
    }

    fn step(&mut self) {
        self.cpu = self.drift(self.cpu, 4.0, 86.0, 14.0);
        self.gpu = self.drift(self.gpu, 2.0, 70.0, 10.0);
        self.mem = self.drift(self.mem, 44.0, 58.0, 0.6);
        self.mem_used = self.mem_total * self.mem / 100.0;
        self.cpu_temp = self.drift(self.cpu_temp, 46.0, 78.0, 2.2);
        self.gpu_temp = self.drift(self.gpu_temp, 38.0, 66.0, 2.0);
        self.disk_r = self.drift(self.disk_r, 0.0, 40.0, 6.0);
        self.disk_w = self.drift(self.disk_w, 0.0, 24.0, 4.0);
        self.net_d = self.drift(self.net_d, 0.0, 6.0, 0.4);
        self.net_u = self.drift(self.net_u, 0.0, 2.0, 0.15);
    }

    fn card(&self, label: &'static str, value: String, sub: Option<String>) -> impl IntoElement {
        let mut col = div()
            .flex()
            .flex_col()
            .px(px(16.))
            .pt(px(10.))
            .child(
                div()
                    .h(px(16.))
                    .line_height(px(16.))
                    .text_size(px(11.))
                    .font_weight(bold())
                    .text_color(rgb(ACCENT))
                    .child(label),
            )
            .child(
                div()
                    .mt(px(4.))
                    .h(px(38.))
                    .line_height(px(38.))
                    .font_family("Segoe UI Variable Display")
                    .text_size(px(28.))
                    .font_weight(bold())
                    .text_color(rgb(TEXT))
                    .child(value),
            );
        if let Some(s) = sub {
            col = col.child(
                div()
                    .mt(px(2.))
                    .h(px(14.))
                    .line_height(px(14.))
                    .text_size(px(10.5))
                    .text_color(rgb(MUTED))
                    .child(s),
            );
        }
        div()
            .flex_1()
            .h(px(92.))
            .rounded(px(14.))
            .bg(surface())
            .border_1()
            .border_color(rgb(LINE))
            .child(col)
    }

    fn chart(
        &self,
        title: &'static str,
        cur: String,
        data: &[f32],
        max_v: f32,
        color: u32,
        fill_alpha: u32,
    ) -> impl IntoElement {
        let data: Vec<f32> = data.to_vec();
        div()
            .flex_1()
            .min_h(px(0.))
            .rounded(px(14.))
            .bg(surface())
            .border_1()
            .border_color(rgb(LINE))
            .px(px(16.))
            .pt(px(8.))
            .pb(px(10.))
            .flex()
            .flex_col()
            .child(
                div()
                    .flex()
                    .flex_row()
                    .justify_between()
                    .items_center()
                    .h(px(24.))
                    .child(
                        div()
                            .text_size(px(12.))
                            .font_weight(bold())
                            .text_color(rgb(MUTED))
                            .child(title),
                    )
                    .child(
                        div()
                            .font_family("Segoe UI Variable Display")
                            .text_size(px(18.))
                            .font_weight(bold())
                            .text_color(rgb(TEXT))
                            .child(cur),
                    ),
            )
            .child(
                canvas(
                    |_, _, _| {},
                    move |bounds, _, window, _| {
                        let gx = bounds.origin.x;
                        let gy = bounds.origin.y + px(6.);
                        let gw = bounds.size.width;
                        let gh = bounds.size.height - px(6.);
                        if gh <= px(8.) || gw <= px(8.) {
                            return;
                        }
                        for i in 0..=3 {
                            let y = gy + gh * (i as f32 / 3.0);
                            window.paint_quad(quad(
                                Bounds {
                                    origin: point(gx, y),
                                    size: size(gw, px(1.)),
                                },
                                px(0.),
                                rgb(GRID),
                                px(0.),
                                gpui::transparent_black(),
                                Default::default(),
                            ));
                        }
                        if data.len() < 2 {
                            return;
                        }
                        let n = data.len();
                        let mut pts = Vec::with_capacity(n);
                        for (i, v) in data.iter().enumerate() {
                            let x = gx + gw * (i as f32 / 59.0);
                            let pv = (v / max_v).clamp(0.0, 1.0);
                            let y = gy + gh - gh * pv;
                            pts.push(point(x, y));
                        }
                        // 面积填充
                        let mut fill = PathBuilder::fill();
                        fill.move_to(pts[0]);
                        for p in pts.iter().skip(1) {
                            fill.line_to(*p);
                        }
                        let bottom = gy + gh;
                        fill.line_to(point(pts[n - 1].x, bottom));
                        fill.line_to(point(pts[0].x, bottom));
                        fill.close();
                        if let Ok(path) = fill.build() {
                            let c = rgb(color).alpha(fill_alpha as f32 / 255.0);
                            window.paint_path(path, c);
                        }
                        // 折线
                        let mut line = PathBuilder::stroke(px(1.8));
                        line.move_to(pts[0]);
                        for p in pts.iter().skip(1) {
                            line.line_to(*p);
                        }
                        if let Ok(path) = line.build() {
                            window.paint_path(path, rgb(color));
                        }
                    },
                )
                .flex_1()
                .min_h(px(0.))
                .w_full(),
            )
    }
}

impl Render for Proto {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        let icons = ["\u{E80F}", "\u{E8FD}", "\u{E7FC}", "\u{E713}"];
        let mut rail = div()
            .w(px(64.))
            .h_full()
            .flex()
            .flex_col()
            .items_center()
            .pt(px(18.))
            .gap(px(10.));
        for (i, ic) in icons.iter().enumerate() {
            let sel = i == 2;
            rail = rail.child(
                div()
                    .size(px(40.))
                    .rounded(px(12.))
                    .flex()
                    .items_center()
                    .justify_center()
                    .bg(if sel { rgb(0xA8C6E1) } else { rgba(RAIL_BTN) })
                    .text_color(if sel { rgb(0x111B29) } else { rgb(TEXT) })
                    .font_family("Segoe Fluent Icons")
                    .text_size(px(17.))
                    .child(*ic),
            );
        }

        let disk_total = self.disk_r + self.disk_w;
        let disk_val = if disk_total >= 100.0 {
            format!("{:.0} MB/s", disk_total)
        } else {
            format!("{:.1} MB/s", disk_total)
        };
        let disk_sub = format!("读 {:.1} · 写 {:.1} MB/s", self.disk_r, self.disk_w);

        let header = div()
            .flex()
            .flex_row()
            .justify_between()
            .items_start()
            .child(
                div()
                    .flex()
                    .flex_col()
                    .child(
                        div()
                            .h(px(16.))
                            .line_height(px(16.))
                            .text_size(px(10.))
                            .font_weight(bold())
                            .text_color(rgb(ACCENT))
                            .child("S E C O N D A R Y   /   S Y S T E M"),
                    )
                    .child(
                        div()
                            .mt(px(4.))
                            .h(px(42.))
                            .line_height(px(42.))
                            .text_size(px(30.))
                            .font_weight(bold())
                            .text_color(rgb(TEXT))
                            .child("性能监测"),
                    ),
            )
            .child(
                div()
                    .mt(px(12.))
                    .font_family("Consolas")
                    .text_size(px(12.))
                    .font_weight(bold())
                    .text_color(rgb(ACCENT))
                    .child("LIVE"),
            );

        let row1 = div()
            .flex()
            .flex_row()
            .gap(px(12.))
            .child(self.card("CPU 使用率", format!("{:.0}%", self.cpu), None))
            .child(self.card("GPU 使用率", format!("{:.0}%", self.gpu), None))
            .child(self.card(
                "内存",
                format!("{:.0}% · {:.1}/{:.0} GB", self.mem, self.mem_used, self.mem_total),
                None,
            ));
        let row2 = div()
            .flex()
            .flex_row()
            .gap(px(12.))
            .child(self.card("CPU 温度", format!("{:.0}°C", self.cpu_temp), None))
            .child(self.card("GPU 温度", format!("{:.0}°C", self.gpu_temp), None))
            .child(self.card("硬盘", disk_val, Some(disk_sub)));

        let net = div()
            .h(px(44.))
            .rounded(px(12.))
            .bg(surface())
            .border_1()
            .border_color(rgb(LINE))
            .flex()
            .flex_row()
            .items_center()
            .child(
                div()
                    .ml(px(16.))
                    .w(px(150.))
                    .text_size(px(14.))
                    .font_weight(bold())
                    .text_color(rgb(TEXT))
                    .child(format!("↓ {:.2} MB/s", self.net_d)),
            )
            .child(
                div()
                    .ml(px(6.))
                    .w(px(150.))
                    .text_size(px(14.))
                    .font_weight(bold())
                    .text_color(rgb(TEXT))
                    .child(format!("↑ {:.2} MB/s", self.net_u)),
            );

        let charts = div()
            .flex_1()
            .min_h(px(0.))
            .flex()
            .flex_col()
            .gap(px(12.))
            .child(self.chart(
                "CPU 使用率 · 60 秒",
                format!("{:.0}%", self.cpu),
                &self.h_cpu,
                100.0,
                ACCENT,
                0x22,
            ))
            .child(self.chart(
                "GPU 使用率 · 60 秒",
                format!("{:.0}%", self.gpu),
                &self.h_gpu,
                100.0,
                0xF2B36B,
                0x22,
            ))
            .child(self.chart(
                "GPU 温度 · 60 秒",
                format!("{:.0}°C", self.gpu_temp),
                &self.h_temp,
                100.0,
                0xE58A7A,
                0x22,
            ));

        div()
            .flex()
            .flex_row()
            .size_full()
            .bg(rgb(CANVAS))
            .font_family("Microsoft YaHei UI")
            .text_color(rgb(TEXT))
            .child(rail)
            .child(
                div()
                    .flex_1()
                    .min_w(px(0.))
                    .h_full()
                    .flex()
                    .flex_col()
                    .px(px(26.))
                    .pt(px(22.))
                    .pb(px(24.))
                    .gap(px(12.))
                    .child(header)
                    .child(row1)
                    .child(row2)
                    .child(net)
                    .child(charts),
            )
    }
}

fn main() {
    application().run(|cx: &mut App| {
        let bounds = Bounds::centered(None, size(px(1080.0), px(720.0)), cx);
        cx.open_window(
            WindowOptions {
                window_bounds: Some(WindowBounds::Windowed(bounds)),
                titlebar: Some(TitlebarOptions {
                    title: Some(SharedString::from("Secondary GPUI 原型")),
                    appears_transparent: true,
                    ..Default::default()
                }),
                ..Default::default()
            },
            |_, cx| cx.new(Proto::new),
        )
        .detach_and_log_err(cx);
        cx.activate(true);
    });
}
