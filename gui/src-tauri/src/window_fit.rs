//! The first window on a small screen.
//!
//! The main window opens at 1200x800 (tauri.conf.json): on Windows at 100 %
//! a visible frame of 1202x832. Windows keeps a new window on the screen but
//! not clear of the taskbar, so the Setup page's footer with "Continue with
//! Generate tags" opened under the taskbar until the user maximised the
//! window: at 1024x768 and 1366x768 the frame is taller than the work area
//! (61 px of it under the taskbar), and at 1440x900 and 1600x900 it fits but
//! Windows placed it 61 px down, 41 px of it under the taskbar
//! (windows-installer-smoke, 1.23.2 and PR #380's build).
//!
//! Right after the window is built, a frame larger than the work area of its
//! monitor is shrunk to it, never below the window's minimum size, and moved
//! into it (to its origin on an axis where it was shrunk); on every OS. On
//! Windows a frame that fits but sticks out of the work area is moved into
//! it as well. Not on macOS, which centres a new window on the screen's
//! visible part, nor on Linux, where the frame's position is not known yet
//! right after the build (tao reports it from the first configure event on).
//! A window inside the work area is left as the system placed it.
//!
//! On Linux a frame too large for the work area is still fitted, from what
//! tao reports before the first configure event: the window's position then
//! (usually 0,0, from before the window manager placed it) and no frame
//! (fit() counts it as 0), so the content shrinks to the work area and a
//! title bar the window manager draws comes on top of that. apply() sets
//! both coordinates: a shrunk axis goes to the work area's origin, and an
//! axis that fits is pinned to the reported position clamped into the work
//! area (from 0,0: the work area's left or top edge), not where the window
//! manager would have placed it. On a 1366x768 screen the 1200x800 window
//! is too tall and fits in width, so it usually opens at the left edge. No
//! small Linux screen was tested, and Wayland compositors may ignore
//! set_position (untested).

use tauri::{PhysicalPosition, PhysicalSize, Runtime, WebviewWindow};

/// A rectangle in physical pixels: a window's frame or a monitor's work area.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Rect {
    pub x: i32,
    pub y: i32,
    pub w: u32,
    pub h: u32,
}

/// What fit() decided: the window's new inner size and the new position of
/// its frame, in physical pixels.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Fit {
    pub inner: (u32, u32),
    pub pos: (i32, i32),
}

/// One axis: the new inner length, the new frame position.
fn axis(pos: i32, outer: u32, inner: u32, min: u32, work_pos: i32, work: u32) -> (u32, i32) {
    let frame = outer - inner;
    let new_inner = if outer > work {
        // Shrink by the overflow, but not below the minimum (nor grow).
        inner.saturating_sub(outer - work).max(min).min(inner)
    } else {
        inner
    };
    let new_outer = i64::from(new_inner) + i64::from(frame);
    // Inside the work area; at its origin when the frame is still larger.
    let lo = i64::from(work_pos);
    let hi = (lo + i64::from(work) - new_outer).max(lo);
    let new_pos = i64::from(pos).clamp(lo, hi);
    (new_inner, new_pos as i32)
}

/// The frame's position right after the build is the one the window will
/// show at: Windows (macOS too, but it already centres the window inside the
/// visible part of the screen; Linux reports it later).
pub const MOVE_INSIDE: bool = cfg!(windows);

/// @p outer the window's frame (position and size), @p inner its content
/// size, @p work its monitor's work area, @p min the content's minimum size.
/// None when the frame is not larger than the work area and, with
/// @p move_inside, lies inside it; then nothing changes. A frame reported
/// smaller than the content (Linux, before the window's first configure
/// event) counts as the content's size.
pub fn fit(outer: Rect, inner: (u32, u32), work: Rect, min: (u32, u32), move_inside: bool) -> Option<Fit> {
    let ow = outer.w.max(inner.0);
    let oh = outer.h.max(inner.1);
    let too_big = ow > work.w || oh > work.h;
    let end = |p: i32, l: u32| i64::from(p) + i64::from(l);
    let outside = outer.x < work.x
        || outer.y < work.y
        || end(outer.x, ow) > end(work.x, work.w)
        || end(outer.y, oh) > end(work.y, work.h);
    if !(too_big || (move_inside && outside)) {
        return None;
    }
    let (iw, x) = axis(outer.x, ow, inner.0, min.0, work.x, work.w);
    let (ih, y) = axis(outer.y, oh, inner.1, min.1, work.y, work.h);
    Some(Fit { inner: (iw, ih), pos: (x, y) })
}

/// What apply() reads from the system: the frame, the content size, the work
/// area and the scale factor.
type Geometry = (Rect, (u32, u32), Rect, f64);

/// Fits @p window to its monitor's work area (fit()). @p min_logical is the
/// window's minimum inner size from tauri.conf.json, in logical pixels.
/// Best effort: when the system reports no monitor or no geometry, the window
/// stays as built.
pub fn apply<R: Runtime>(window: &WebviewWindow<R>, min_logical: (Option<f64>, Option<f64>)) {
    let geometry = || -> tauri::Result<Option<Geometry>> {
        let Some(monitor) = window.current_monitor()? else {
            return Ok(None);
        };
        let pos = window.outer_position()?;
        let size = window.outer_size()?;
        let inner = window.inner_size()?;
        let work = monitor.work_area();
        Ok(Some((
            Rect { x: pos.x, y: pos.y, w: size.width, h: size.height },
            (inner.width, inner.height),
            Rect { x: work.position.x, y: work.position.y, w: work.size.width, h: work.size.height },
            window.scale_factor()?,
        )))
    };
    let Ok(Some((outer, inner, work, scale))) = geometry() else {
        return;
    };
    let px = |l: Option<f64>| l.map_or(0, |l| (l * scale).ceil() as u32);
    let min = (px(min_logical.0), px(min_logical.1));
    if let Some(f) = fit(outer, inner, work, min, MOVE_INSIDE) {
        if f.inner != inner {
            let _ = window.set_size(PhysicalSize::new(f.inner.0, f.inner.1));
        }
        let _ = window.set_position(PhysicalPosition::new(f.pos.0, f.pos.1));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const fn r(x: i32, y: i32, w: u32, h: u32) -> Rect {
        Rect { x, y, w, h }
    }
    /// tauri.conf.json's minimum, 960x600, at 100 %.
    const MIN: (u32, u32) = (960, 600);

    /// fit() of a frame too large for the work area: the same with and
    /// without the move-inside rule.
    fn shrunk(outer: Rect, inner: (u32, u32), work: Rect, min: (u32, u32)) -> Fit {
        let f = fit(outer, inner, work, min, false);
        assert_eq!(f, fit(outer, inner, work, min, true), "the move-inside rule changed a shrink");
        f.expect("a frame larger than the work area is fitted")
    }

    // The frames below are GetWindowRect's, as windows-installer-smoke
    // records them ("rect"): the visible frame plus Windows 10/11's invisible
    // borders, 7 px left, right and below at 96 dpi (1200x800 inside a
    // 1202x832 visible frame is 1216x839).

    #[test]
    fn a_window_inside_the_work_area_is_left_alone() {
        // 1920x1080 at 100 % (run 49805233435): 1216x839 at 78,78.
        for m in [false, true] {
            assert_eq!(fit(r(78, 78, 1216, 839), (1200, 800), r(0, 0, 1920, 1032), MIN, m), None);
            // Exactly the work area.
            assert_eq!(fit(r(0, 0, 1024, 720), (1008, 681), r(0, 0, 1024, 720), MIN, m), None);
        }
    }

    #[test]
    fn too_tall_and_too_wide_is_shrunk_to_the_work_area_at_its_origin() {
        // 1024x768 at 100 %, taskbar 48 px (1.23.2, run 49769245667):
        // Windows clamped the frame to 1044x788 at 0,0.
        let f = shrunk(r(0, 0, 1044, 788), (1028, 749), r(0, 0, 1024, 720), MIN);
        assert_eq!(f, Fit { inner: (1008, 681), pos: (0, 0) });
        // The new frame (inner + 16 x 39) is the work area: run 49805233435
        // recorded 1024x720 at 0,0 (visible 1010x713 at 7,0) on ARM64.
        assert_eq!((f.inner.0 + 16, f.inner.1 + 39), (1024, 720));
    }

    #[test]
    fn only_the_axis_that_overflows_is_shrunk_and_the_other_keeps_its_place() {
        // 1366x768 at 100 % (run 49808064938): 1216x788 at 104,0 became
        // 1216x720 (its window-only screenshot).
        let f = shrunk(r(104, 0, 1216, 788), (1200, 749), r(0, 0, 1366, 720), MIN);
        assert_eq!(f, Fit { inner: (1200, 681), pos: (104, 0) });
        // 1920x1080 at 125 %: 1200x800 is 1500x1000 physical, a frame of
        // about 1520x1049, here at 97,97; the work area is 1920x1020.
        let f = shrunk(r(97, 97, 1520, 1049), (1500, 1000), r(0, 0, 1920, 1020), (1200, 750));
        assert_eq!(f, Fit { inner: (1500, 971), pos: (97, 0) });
        // Too wide only (a portrait screen): x to the origin, y kept.
        let f = shrunk(r(40, 60, 1216, 839), (1200, 800), r(0, 0, 1080, 1872), MIN);
        assert_eq!(f, Fit { inner: (1064, 800), pos: (0, 60) });
    }

    #[test]
    fn never_below_the_minimum_size() {
        // 1366x768 at 125 %: the minimum 960x600 is 1200x750 physical, which
        // with its frame does not fit 708 px; the window keeps the minimum and
        // goes to the work area's top (as close as it can get).
        let f = shrunk(r(30, 30, 1520, 1049), (1500, 1000), r(0, 0, 1366, 708), (1200, 750));
        assert_eq!(f, Fit { inner: (1346, 750), pos: (0, 0) });
        // A content already narrower than the minimum is not widened.
        let f = shrunk(r(0, 0, 900, 700), (884, 661), r(0, 0, 800, 600), MIN);
        assert_eq!(f, Fit { inner: (884, 600), pos: (0, 0) });
    }

    #[test]
    fn a_frame_that_fits_but_sticks_out_is_moved_in_on_windows_only() {
        // 1440x900 and 1600x900 at 100 % (run 49808064938): Windows placed
        // 1216x839 at 78,61 and 104,61; its bottom (900) is 48 px below the
        // work area's (852), the footer's button under the taskbar.
        assert_eq!(fit(r(78, 61, 1216, 839), (1200, 800), r(0, 0, 1440, 852), MIN, false), None);
        let f = fit(r(78, 61, 1216, 839), (1200, 800), r(0, 0, 1440, 852), MIN, true);
        assert_eq!(f, Some(Fit { inner: (1200, 800), pos: (78, 13) }));
        let f = fit(r(104, 61, 1216, 839), (1200, 800), r(0, 0, 1600, 852), MIN, true);
        assert_eq!(f, Some(Fit { inner: (1200, 800), pos: (104, 13) }));
        // Off the left or the top: moved right or down, the size kept.
        let f = fit(r(-20, -5, 1216, 839), (1200, 800), r(0, 0, 1920, 1032), MIN, true);
        assert_eq!(f, Some(Fit { inner: (1200, 800), pos: (0, 0) }));
    }

    #[test]
    fn work_areas_off_the_origin() {
        // Taskbar at the top (48 px), and a second monitor to the left of the
        // primary one (negative coordinates).
        let f = shrunk(r(0, 48, 1216, 839), (1200, 800), r(0, 48, 1366, 720), MIN);
        assert_eq!(f, Fit { inner: (1200, 681), pos: (0, 48) });
        let f = shrunk(r(-1300, 10, 1216, 839), (1200, 800), r(-1366, 0, 1366, 720), MIN);
        assert_eq!(f, Fit { inner: (1200, 681), pos: (-1300, 0) });
        let f = shrunk(r(-1300, 10, 1216, 839), (1200, 800), r(-1024, 0, 1024, 720), MIN);
        assert_eq!(f, Fit { inner: (1008, 681), pos: (-1024, 0) });
    }

    #[test]
    fn a_frame_reported_smaller_than_the_content_counts_as_the_content() {
        // Linux right after build: tao 0.35 knows no frame before the
        // window's first configure event and can report one smaller than the
        // content; the content's size still decides. The width fits, but x is
        // pinned to the reported 0 (the work area's left edge).
        assert_eq!(fit(r(0, 0, 0, 0), (1200, 800), r(0, 27, 1920, 1053), MIN, false), None);
        let f = shrunk(r(0, 0, 0, 0), (1200, 800), r(0, 27, 1366, 741), MIN);
        assert_eq!(f, Fit { inner: (1200, 741), pos: (0, 27) });
    }
}
