//! The first window on a small screen.
//!
//! The main window opens at 1200x800 (tauri.conf.json): on Windows at 100 %
//! a visible frame of 1202x832. Windows keeps a new window on the screen but
//! not clear of the taskbar, so on a work area less than about
//! 880 px high (1366x768, 1920x1080 at 125 % or more) the Setup page's footer
//! with "Continue with Generate tags" opened under the taskbar until the user
//! maximised the window (windows-installer-smoke at 1024x768: 61 px under it).
//! Right after the window is built, a frame larger than the work area of its
//! monitor is shrunk to it, never below the window's minimum size, and moved
//! into it (to its origin on an axis where it was shrunk). A window that fits
//! is left as the system placed it. The same on every OS.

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

/// @p outer the window's frame (position and size), @p inner its content
/// size, @p work its monitor's work area, @p min the content's minimum size.
/// None when the frame is not larger than the work area; then nothing
/// changes, wherever the system placed the window. A frame reported smaller
/// than the content (Linux, before the window's first configure event)
/// counts as the content's size.
pub fn fit(outer: Rect, inner: (u32, u32), work: Rect, min: (u32, u32)) -> Option<Fit> {
    let ow = outer.w.max(inner.0);
    let oh = outer.h.max(inner.1);
    if ow <= work.w && oh <= work.h {
        return None;
    }
    let (iw, x) = axis(outer.x, ow, inner.0, min.0, work.x, work.w);
    let (ih, y) = axis(outer.y, oh, inner.1, min.1, work.y, work.h);
    Some(Fit { inner: (iw, ih), pos: (x, y) })
}

/// Fits @p window to its monitor's work area (fit()). @p min_logical is the
/// window's minimum inner size from tauri.conf.json, in logical pixels.
/// Best effort: when the system reports no monitor or no geometry, the window
/// stays as built.
pub fn apply<R: Runtime>(window: &WebviewWindow<R>, min_logical: (Option<f64>, Option<f64>)) {
    let geometry = || -> tauri::Result<Option<(Rect, (u32, u32), Rect, f64)>> {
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
    if let Some(f) = fit(outer, inner, work, min) {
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

    #[test]
    fn a_window_that_fits_is_left_alone() {
        // 1920x1080 at 100 %, taskbar 48 px: the frame windows-installer-smoke
        // measured at 85,78 (1202x832 visible; GetWindowRect adds 7 px of
        // invisible border left, right and below).
        assert_eq!(fit(r(78, 78, 1216, 839), (1200, 800), r(0, 0, 1920, 1032), MIN), None);
        // Exactly the work area.
        assert_eq!(fit(r(0, 0, 1024, 720), (1008, 681), r(0, 0, 1024, 720), MIN), None);
        // Fits in size but placed partly below the work area: not moved (only
        // an oversized frame is; Linux reports no reliable position here).
        assert_eq!(fit(r(500, 300, 1216, 839), (1200, 800), r(0, 0, 1600, 852), MIN), None);
    }

    #[test]
    fn too_tall_and_too_wide_is_shrunk_to_the_work_area_at_its_origin() {
        // 1024x768 at 100 %, taskbar 48 px: the visible frame
        // windows-installer-smoke measured, 1030x781 at 7,0, is with
        // GetWindowRect's invisible borders 1044x788 at 0,0.
        let f = fit(r(0, 0, 1044, 788), (1028, 749), r(0, 0, 1024, 720), MIN).unwrap();
        assert_eq!(f, Fit { inner: (1008, 681), pos: (0, 0) });
        // The new frame (inner + 16 x 39 of frame) is the work area.
        assert_eq!((f.inner.0 + 16, f.inner.1 + 39), (1024, 720));
    }

    #[test]
    fn only_the_axis_that_overflows_is_shrunk_and_the_other_keeps_its_place() {
        // 1920x1080 at 125 % (1536x864 logical): 1200x800 is 1500x1000
        // physical, a frame of about 1520x1049, here at 97,97; the work area
        // is 1920x1020.
        let f = fit(r(97, 97, 1520, 1049), (1500, 1000), r(0, 0, 1920, 1020), (1200, 750)).unwrap();
        assert_eq!(f, Fit { inner: (1500, 971), pos: (97, 0) });
        // Too wide only (a portrait screen): x to the origin, y kept.
        let f = fit(r(40, 60, 1216, 839), (1200, 800), r(0, 0, 1080, 1872), MIN).unwrap();
        assert_eq!(f, Fit { inner: (1064, 800), pos: (0, 60) });
    }

    #[test]
    fn never_below_the_minimum_size() {
        // 1366x768 at 125 %: the minimum 960x600 is 1200x750 physical, which
        // with its frame does not fit 708 px; the window keeps the minimum and
        // goes to the work area's origin (as close as it can get).
        let f = fit(r(30, 30, 1520, 1049), (1500, 1000), r(0, 0, 1366, 708), (1200, 750)).unwrap();
        assert_eq!(f, Fit { inner: (1346, 750), pos: (0, 0) });
        // A content already narrower than the minimum is not widened.
        let f = fit(r(0, 0, 900, 700), (884, 661), r(0, 0, 800, 600), MIN).unwrap();
        assert_eq!(f, Fit { inner: (884, 600), pos: (0, 0) });
    }

    #[test]
    fn work_areas_off_the_origin() {
        // Taskbar at the top (48 px) or on the left, and a second monitor to
        // the left of the primary one (negative coordinates).
        let f = fit(r(0, 48, 1216, 839), (1200, 800), r(0, 48, 1366, 720), MIN).unwrap();
        assert_eq!(f, Fit { inner: (1200, 681), pos: (0, 48) });
        let f = fit(r(-1300, 10, 1216, 839), (1200, 800), r(-1366, 0, 1366, 720), MIN).unwrap();
        assert_eq!(f, Fit { inner: (1200, 681), pos: (-1300, 0) });
        let f = fit(r(-1300, 10, 1216, 839), (1200, 800), r(-1024, 0, 1024, 720), MIN).unwrap();
        assert_eq!(f, Fit { inner: (1008, 681), pos: (-1024, 0) });
    }

    #[test]
    fn a_frame_reported_smaller_than_the_content_counts_as_the_content() {
        // Linux right after build: tao 0.35 knows no frame before the
        // window's first configure event and can report one smaller than the
        // content; the content's size still decides.
        assert_eq!(fit(r(0, 0, 0, 0), (1200, 800), r(0, 27, 1920, 1053), MIN), None);
        let f = fit(r(0, 0, 0, 0), (1200, 800), r(0, 27, 1366, 741), MIN).unwrap();
        assert_eq!(f, Fit { inner: (1200, 741), pos: (0, 27) });
    }
}
