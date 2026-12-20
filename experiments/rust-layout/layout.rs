//! Master on the left, stack on the right. All coordinates are output-local logical pixels.

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Rect {
    pub x: i32,
    pub y: i32,
    pub width: i32,
    pub height: i32,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PanelReserve {
    None,
    Top(i32),
    Bottom(i32),
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct WindowSpec {
    pub id: u64,
    pub min_width: i32,
    pub min_height: i32,
}

/// Supply windows in opening order with unique, stable IDs. Returns one entry
/// per input, in that same order. A hidden window has no rectangle; a visible
/// rectangle has positive size and half-open bounds within the usable output.
///
/// If any tile falls below a client's minimum (or one pixel), the active
/// window alone gets the work area, even if its own minimum is larger.
/// Missing or stale active IDs fall back to the first window. If the area
/// is empty, nothing is visible. No windows are removed in either case.
pub fn layout(
    output: (i32, i32),
    panel: PanelReserve,
    windows: &[WindowSpec],
    active: Option<u64>,
) -> Vec<(u64, Option<Rect>)> {
    let (width, height) = (output.0.max(0), output.1.max(0));
    let reserve = match panel {
        PanelReserve::None => 0,
        PanelReserve::Top(h) | PanelReserve::Bottom(h) => h.clamp(0, height),
    };
    let area = Rect {
        x: 0,
        y: if matches!(panel, PanelReserve::Top(_)) { reserve } else { 0 },
        width,
        height: height - reserve,
    };
    if windows.is_empty() || width == 0 || area.height == 0 {
        return windows.iter().map(|w| (w.id, None)).collect();
    }
    if windows.len() == 1 {
        return vec![(windows[0].id, Some(area))];
    }

    let left = width / 2;
    let stack = windows.len() - 1;
    // Once there are more rows than pixels no normal layout can fit.
    if left > 0 && stack <= area.height as usize {
        let row_height = area.height / stack as i32;
        let mut tiles = Vec::with_capacity(windows.len());
        let mut y = area.y;
        for (i, w) in windows.iter().enumerate() {
            let tile = if i == 0 {
                Rect { width: left, ..area }
            } else {
                let height = if i == stack {
                    area.height - (y - area.y)
                } else {
                    row_height
                };
                let tile = Rect { x: left, y, width: width - left, height };
                y += height;
                tile
            };
            if tile.width < w.min_width || tile.height < w.min_height {
                break;
            }
            tiles.push((w.id, Some(tile)));
        }
        if tiles.len() == windows.len() {
            return tiles;
        }
    }

    let active = active.filter(|id| windows.iter().any(|w| w.id == *id))
        .unwrap_or(windows[0].id);
    windows.iter().map(|w| (w.id, (w.id == active).then_some(area))).collect()
}

#[cfg(test)]
mod tests {
    use super::*;
    use PanelReserve::{Bottom, None as NoPanel, Top};

    fn window(id: u64) -> WindowSpec {
        WindowSpec { id, min_width: 0, min_height: 0 }
    }

    fn rect(x: i32, y: i32, width: i32, height: i32) -> Option<Rect> {
        Some(Rect { x, y, width, height })
    }

    #[test]
    fn exact_three_window_fixture() {
        let windows = [window(50), window(3), window(12)];
        assert_eq!(layout((1920, 1080), Top(32), &windows, Some(3)), vec![
            (50, rect(0, 32, 960, 1048)),
            (3, rect(960, 32, 960, 524)),
            (12, rect(960, 556, 960, 524)),
        ]);
    }

    #[test]
    fn zero_one_two_and_panel_visibility() {
        assert!(layout((15, 11), NoPanel, &[], None).is_empty());
        let windows = [window(9), window(1)];
        for (panel, y, height) in [(NoPanel, 0, 11), (Top(3), 3, 8), (Bottom(3), 0, 8)] {
            assert_eq!(layout((15, 11), panel, &windows[..1], None), [(9, rect(0, y, 15, height))]);
            assert_eq!(layout((15, 11), panel, &windows, Some(1)),
                [(9, rect(0, y, 7, height)), (1, rect(7, y, 8, height))]);
        }
    }

    #[test]
    fn entire_remainder_goes_to_last_row_and_right_column() {
        let windows = [window(3), window(1), window(4), window(2)];
        let tiles = [(3, rect(0, 1, 4, 8)), (1, rect(4, 1, 5, 2)),
                     (4, rect(4, 3, 5, 2)), (2, rect(4, 5, 5, 4))];
        for active in [Some(1), Some(3), None] {
            assert_eq!(layout((9, 9), Top(1), &windows, active), tiles);
        }
        assert_eq!(layout((9, 9), Top(1), &windows[1..], None)[0], (1, rect(0, 1, 4, 8)));
    }

    #[test]
    fn minimums_hide_without_dropping_ids_and_resize_restores_tiles() {
        let mut windows = [window(10), window(5), window(1)];
        windows[2].min_width = 5;
        windows[1].min_height = 3;
        for (size, panel, area) in [
            ((8, 8), Top(1), rect(0, 1, 8, 7)), // fails width
            ((9, 6), Bottom(1), rect(0, 0, 9, 5)), // fails height
        ] {
            for (active, visible) in [(Some(1), 1), (Some(5), 5), (None, 10), (Some(99), 10)] {
                assert_eq!(layout(size, panel, &windows, active), windows.map(|w| {
                    (w.id, if w.id == visible { area } else { None })
                }));
            }
        }
        assert_eq!(layout((9, 7), Top(1), &windows, Some(5)),
                   [(10, rect(0, 1, 4, 6)), (5, rect(4, 1, 5, 3)), (1, rect(4, 4, 5, 3))]);
    }

    #[test]
    fn zero_area_negative_sizes_and_oversized_panels() {
        let windows = [window(7), window(8)];
        for (size, panel) in [
            ((0, 42), NoPanel), ((10, 0), NoPanel), ((i32::MIN, 8), NoPanel),
            ((8, i32::MIN), Top(12)), ((9, 8), Top(i32::MAX)), ((9, 8), Bottom(8)),
        ] {
            assert_eq!(layout(size, panel, &windows, Some(8)), [(7, None), (8, None)]);
        }
        assert_eq!(layout((8, 4), Top(i32::MIN), &windows, None),
                   layout((8, 4), NoPanel, &windows, None));
    }

    #[test]
    fn too_many_rows_and_one_pixel_outputs_keep_only_active() {
        let windows = [window(2), window(3), window(4), window(1)];
        for size in [(1, 1), (1, 10), (100, 2)] {
            assert_eq!(layout(size, NoPanel, &windows, Some(4)),
                       [(2, None), (3, None), (4, rect(0, 0, size.0, size.1)), (1, None)]);
        }
        let oversized = WindowSpec { id: 8, min_width: i32::MAX, min_height: i32::MAX };
        assert_eq!(layout((4, 2), NoPanel, &[oversized], None), [(8, rect(0, 0, 4, 2))]);
    }

    #[test]
    fn maximum_coordinates_do_not_overflow() {
        let m = i32::MAX;
        let windows = [window(8), window(9), window(7)];
        assert_eq!(layout((m, m), Top(m - 3), &windows, None), [
            (8, rect(0, m - 3, m / 2, 3)), (9, rect(m / 2, m - 3, m / 2 + 1, 1)),
            (7, rect(m / 2, m - 2, m / 2 + 1, 2)),
        ]);
    }

    #[test]
    fn every_available_pixel_has_exactly_one_owner() {
        let windows: Vec<_> = (0..6).map(window).collect();
        for width in 0..10 {
            for height in 0..10 {
                for panel in [NoPanel, Top(3), Bottom(3)] {
                    for count in 1..=windows.len() {
                        let placements = layout((width, height), panel, &windows[..count], Some(1));
                        for y in 0..height {
                            for x in 0..width {
                                let hits = placements.iter().filter_map(|(_, r)| *r).filter(|r| {
                                    x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height
                                }).count();
                                let usable = match panel {
                                    Top(h) => y >= h,
                                    Bottom(h) => y < height - h,
                                    NoPanel => true,
                                };
                                assert_eq!(hits, usize::from(usable));
                            }
                        }
                    }
                }
            }
        }
    }
}
