#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""What shale promises a client, one row for each protocol: requests and the events that must come (wire.py). Each row
is a new client with one window a. Afterwards the client dies with its objects, and no window may be left."""
import os
import re
import signal
import socket
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'support'))
from session import Failed, write_cursor_theme  # noqa: E402
from stage import FAKES, Stage  # noqa: E402
from wire import Wire  # noqa: E402

DATA = 'pipe r w; o.receive text/plain $w; expect {0}.send text/plain $fd; write $fd words; read $r words'
UNMAPPED = 'surface b; wm.get_xdg_surface b.xdg b; b.xdg.get_toplevel b.top'

PRESS = 'bind s wl_seat; s.get_pointer p; to a 640 360; press; release; expect p.button $press * 272 1'
TOKEN = 'x.get_activation_token {0}; {0}.set_serial $press s; {0}.set_surface a; {0}.commit; expect {0}.done $token'
NEW = 'surface b; wm.get_xdg_surface b.xdg b; b.xdg.get_toplevel b.top; b.top.set_app_id b'
TOPLEVEL = 'bind s wl_seat; bind m zwlr_foreign_toplevel_manager_v1; expect m.toplevel $t'
# What a sandbox does not see is a list in docs/wayland-protocols.md, for people and for this test.
PAGE = (Path(__file__).resolve().parents[2]/'docs/wayland-protocols.md').read_text()
PRIVILEGED = re.findall(r'^- `(\w+)`', PAGE, re.M)
HARMLESS = ('ext_idle_notifier_v1', 'org_kde_kwin_server_decoration_manager', 'wl_compositor', 'wl_data_device_manager', 'wl_drm', 'wl_output', 'wl_seat',
            'wl_shm', 'wl_subcompositor', 'wp_alpha_modifier_v1', 'wp_color_manager_v1', 'wp_commit_timing_manager_v1', 'wp_content_type_manager_v1',
            'wp_cursor_shape_manager_v1', 'wp_fifo_manager_v1', 'wp_fractional_scale_manager_v1', 'wp_linux_drm_syncobj_manager_v1', 'wp_presentation',
            'wp_single_pixel_buffer_manager_v1', 'wp_tearing_control_manager_v1', 'wp_viewporter', 'xdg_activation_v1', 'xdg_system_bell_v1',
            'xdg_toplevel_drag_manager_v1', 'xdg_toplevel_icon_manager_v1', 'xdg_wm_base', 'xdg_wm_dialog_v1', 'xwayland_shell_v1',
            'zwp_idle_inhibit_manager_v1', 'zwp_keyboard_shortcuts_inhibit_manager_v1', 'zwp_linux_dmabuf_v1', 'zwp_pointer_constraints_v1',
            'zwp_pointer_gestures_v1', 'zwp_primary_selection_device_manager_v1', 'zwp_relative_pointer_manager_v1', 'zwp_tablet_manager_v2',
            'zwp_text_input_manager_v3', 'zxdg_decoration_manager_v1', 'zxdg_exporter_v2', 'zxdg_importer_v2', 'zxdg_output_manager_v1')
GONE = '{0}.attach null 0 0; {0}.commit; {0}.top.set_app_id {1}'  # its client takes it off the monitor, and shows it again later
DIALOG = 'bind m xdg_wm_dialog_v1; m.get_xdg_dialog d a.top'
BEHIND = 'window b; buffer r 1280 1024 ffff0000; b.attach r 0 0; b.damage 0 0 1280 1024; b.commit; node a -t floating'
EDGE = ('wm.create_positioner q; q.set_size 240 160; q.set_anchor_rect 1268 708 8 8; q.set_anchor 8; q.set_gravity 8; '
        'q.set_constraint_adjustment 15')
CORNER = 'wm.create_positioner k; k.set_size 40 40; k.set_anchor_rect 0 0 1 1; k.set_anchor 5; k.set_gravity 8'
HEADS = ('bind m zwlr_output_manager_v1; expect m.head $h; expect m.head $i; expect m.done $serial')
TYPING = ('bind s wl_seat; bind i zwp_input_method_manager_v2; i.get_input_method s v; bind m zwp_text_input_manager_v3; '
          'm.get_text_input t s; expect t.enter a; t.enable; t.set_surrounding_text hello 5 5; t.commit; '
          'expect v.activate; expect v.surrounding_text hello 5 5; expect v.done')
# A client with a seat of its own, whose pointer is on the window a
REMOTE = ('bind s wl_seat; s.get_keyboard k; expect k.keymap 1 $map $size; bind m ext_transient_seat_manager_v1; m.create t; expect t.ready *; '
          'bind r wl_seat 1; bind p zwlr_virtual_pointer_manager_v1; p.create_virtual_pointer r v; expect r.capabilities 1; r.get_pointer q; '
          'middle a $x $y; v.motion_absolute 1 $x $y 2560 720; v.frame; expect q.enter $enter a * *')
# A drag with the mouse that takes a window along
TAKES = ('bind s wl_seat; s.get_pointer p; to a 640 360; press; expect p.button $press * 272 1; bind e wl_data_device_manager; e.get_data_device d s; '
         'e.create_data_source x; x.offer text/plain; x.set_actions 1; bind g xdg_toplevel_drag_manager_v1; g.get_xdg_toplevel_drag y x')

ROWS = [
    ('wl_subcompositor', 'bind c wl_subcompositor; surface b; c.get_subsurface u b a; u.set_position 10 10; '
     'buffer b.buffer 20 20; b.attach b.buffer 0 0; b.commit; a.commit; u.set_desync; u.place_above a; b.commit; '
     'a.commit; u.destroy; b.destroy'),
    ('wp_viewporter', 'bind m wp_viewporter; m.get_viewport v a; v.set_source 10 10 80 80; v.set_destination 100 100; '
     'a.commit'),
    # gpui at a fractional scale: the buffer scale has no effect on the size when there is a destination
    ('wp_viewporter: a buffer scale of 2 with an odd size', 'bind m wp_viewporter; m.get_viewport v a; '
     'v.set_destination 100 100; a.set_buffer_scale 2; buffer odd 101 101; a.attach odd 0 0; a.commit'),
    # Rounding can put the cut a hair beside the buffer, where wlroots would stop
    *[(f'a buffer turned by {turn}, its shadow is cut', f'buffer shade 340 340 ff00ff00; a.set_buffer_transform {turn}; '
       f'node a -t floating; a.xdg.set_window_geometry 37 37 303 303; a.attach shade 0 0; a.commit; size a 303 303') for turn in (1, 2, 3)],
    ('wp_fractional_scale', 'ipc monitor HEADLESS-1 --scale 1.5; bind m wp_fractional_scale_manager_v1; '
     'm.get_fractional_scale f a; a.commit; expect f.preferred_scale 180; ipc monitor HEADLESS-1 --scale 1; '
     'expect f.preferred_scale 120'),
    ('wp_single_pixel_buffer', 'bind m wp_single_pixel_buffer_manager_v1; bind v wp_viewporter; v.get_viewport p a; '
     'p.set_destination 100 100; m.create_u32_rgba_buffer b 4294967295 0 0 4294967295; a.attach b 0 0; a.commit'),
    ('wp_alpha_modifier', 'bind m wp_alpha_modifier_v1; m.get_surface s a; s.set_multiplier 2147483647; a.commit; '
     's.destroy; a.commit'),
    ('wp_presentation', 'bind m wp_presentation; expect m.clock_id 1; m.feedback a f; a.damage 0 0 9 9; a.commit; '
     'expect f.presented * * * * * * *'),
    ('zxdg_decoration', f'{UNMAPPED}; bind m zxdg_decoration_manager_v1; m.get_toplevel_decoration d b.top; show b; '
     'expect d.configure 2; d.set_mode 1; none d.*'),  # it stays 2, the side of the server
    ('org_kde_kwin_server_decoration', 'bind m org_kde_kwin_server_decoration_manager; expect m.default_mode 2; '
     'm.create d a; expect d.mode 2; d.request_mode 1; expect d.mode 1; none d.*; d.release'),  # GTK 3 asks until it is 1
    ('wp_content_type', 'bind m wp_content_type_manager_v1; m.get_surface_content_type t a; t.set_content_type 1; '
     'a.commit; t.set_content_type 3; a.commit; t.destroy; a.commit'),
    ('wp_tearing_control', 'ipc config render.allow_tearing true; a.top.set_fullscreen null; bind m wp_tearing_control_manager_v1; m.get_tearing_control t a; t.set_presentation_hint 1; '
     'a.commit; t.set_presentation_hint 0; a.commit; t.destroy; a.commit; ipc config render.allow_tearing false'),
    ('wp_color_management', 'bind m wp_color_manager_v1; expect m.supported_feature 1; expect m.done; '
     'm.create_parametric_creator p; p.set_tf_named 2; p.set_primaries_named 1; p.create d; expect d.ready *; '
     'm.get_surface s a; s.set_image_description d 0; a.commit; s.unset_image_description; a.commit'),
    ('wp_fifo and wp_commit_timing', 'bind m wp_fifo_manager_v1; m.get_fifo f a; a.frame one; f.set_barrier; a.commit; '
     'f.wait_barrier; a.frame two; a.commit; f.destroy; expect one.done $one; expect two.done $two; '
     'apart $one $two 8; bind n wp_commit_timing_manager_v1; n.get_timer t a; soon $high $low $nano; '
     't.set_timestamp $high $low $nano; a.frame three; a.commit; t.destroy; expect three.done *; passed'),
    ('zwlr_gamma_control: no table on this backend', 'bind m zwlr_gamma_control_manager_v1; bind o wl_output; '
     'm.get_gamma_control g o; expect g.failed'),
    ('ext_data_control', 'bind s wl_seat; bind m ext_data_control_manager_v1; m.get_data_device d s; '
     'm.create_data_source x; x.offer text/plain; d.set_selection x; expect d.data_offer $o; expect d.selection $o; '
     + DATA.format('x').replace('o.receive', '$o.receive')),
    ('ext_data_control: primary', 'bind s wl_seat; bind m ext_data_control_manager_v1; m.get_data_device d s; '
     'm.create_data_source x; x.offer text/plain; d.set_primary_selection x; expect d.data_offer $o; '
     'expect d.primary_selection $o; ' + DATA.format('x').replace('o.receive', '$o.receive')),
    ('zwp_primary_selection', f'{PRESS}; bind m zwp_primary_selection_device_manager_v1; m.get_device d s; '
     'm.create_source x; x.offer text/plain; d.set_selection x $press; expect d.data_offer $o; expect d.selection $o; '
     + DATA.format('x').replace('o.receive', '$o.receive')),
    ('zwlr_data_control', 'bind s wl_seat; bind m zwlr_data_control_manager_v1; m.get_data_device d s; '
     'm.create_data_source x; x.offer text/plain; d.set_selection x; expect d.data_offer $o; expect d.selection $o; '
     + DATA.format('x').replace('o.receive', '$o.receive') + '; x.destroy; expect d.selection null'),
    ('zxdg_exporter and importer', 'bind e zxdg_exporter_v2; bind i zxdg_importer_v2; e.export_toplevel x a; '
     'expect x.handle $h; i.import_toplevel y $h; none y.destroyed; x.destroy; expect y.destroyed'),
    ('xdg_system_bell', 'bind m xdg_system_bell_v1; m.ring a'),
    ('xdg_wm_dialog', 'bind m xdg_wm_dialog_v1; m.get_xdg_dialog d a.top; d.set_modal; d.unset_modal; d.destroy'),
    ('xdg_toplevel_icon', 'bind m xdg_toplevel_icon_manager_v1; expect m.icon_size *; expect m.done; m.create_icon i; '
     'i.set_name terminal; buffer b 32 32; i.add_buffer b 1; m.set_icon a.top i; i.destroy; b.destroy; a.commit; '
     'ipc overview open; m.set_icon a.top null; ipc overview close'),
    ('ext_idle_notifier and idle_inhibit: only while the window is on the monitor', 'bind s wl_seat; '
     'bind m ext_idle_notifier_v1; bind i zwp_idle_inhibit_manager_v1; i.create_inhibitor x a; '
     'm.get_idle_notification n 1 s; m.get_input_idle_notification all 1 s; expect all.idled; none n.idled; '
     'ipc subspace -f other; expect n.idled; ipc subspace -f home; expect n.resumed; x.destroy; expect n.idled; key 30; '
     'expect n.resumed'),
    ('idle_inhibit: a bar, on each workspace, while it is on a monitor that is awake', 'bar b; bind s wl_seat; bind m ext_idle_notifier_v1; '
     'bind i zwp_idle_inhibit_manager_v1; i.create_inhibitor x b; m.get_idle_notification n 1 s; m.get_input_idle_notification all 1 s; '
     'expect all.idled; ipc subspace -f other; settle; none n.idled; ipc monitor HEADLESS-1 --awake false; expect n.idled; '
     'ipc monitor HEADLESS-1 --awake true; expect n.resumed; settle; none n.idled; b.attach null 0 0; b.commit; expect n.idled'),
    ('zwlr_output_power', 'bind o wl_output; bind m zwlr_output_power_manager_v1; m.get_output_power p o; '
     'expect p.mode 1; p.set_mode 0; expect p.mode 0; p.set_mode 1; expect p.mode 1'),
    ('zwlr_foreign_toplevel', 'bind s wl_seat; bind o wl_output; bind m zwlr_foreign_toplevel_manager_v1; '
     'expect m.toplevel $t; expect $t.app_id a; $t.set_minimized; expect $t.state 1; $t.activate s; expect $t.state 2; '
     '$t.set_fullscreen o; expect $t.state 2,3; $t.unset_fullscreen; expect $t.state 2; $t.close; '
     'expect a.top.close; none $t.closed'),
    ('zwlr_foreign_toplevel: a frame tells nothing, a title is told once', 'bind m zwlr_foreign_toplevel_manager_v1; '
     'expect m.toplevel $t; drop; a.frame one; a.damage 0 0 9 9; a.commit; expect one.done *; none $t.*; '
     'a.top.set_title new; a.commit; expect $t.title new; expect $t.done; none $t.*'),
    ('zwlr_foreign_toplevel: a child', f'bind m zwlr_foreign_toplevel_manager_v1; expect m.toplevel $t; {NEW}; '
     'b.top.set_parent a.top; show b; expect m.toplevel $u; expect $u.parent $t; b.top.set_parent null; '
     'expect $u.parent null'),
    ('wp_cursor_shape', 'bind s wl_seat; s.get_pointer p; bind m wp_cursor_shape_manager_v1; m.get_pointer c p; '
     'to a 640 360; expect p.enter $enter a * *; c.set_shape $enter 8; c.destroy'),
    ('wp_cursor_shape: of a lock', 'ipc config cursor.theme squares; bind s wl_seat; s.get_pointer p; bind m ext_session_lock_manager_v1; '
     'bind o wl_output; bind c wp_cursor_shape_manager_v1; c.get_pointer d p; to a 640 360; m.lock l; expect l.locked; surface b; '
     'l.get_lock_surface x b o; expect x.configure $n 1280 720; x.ack_configure $n; buffer n 1280 720; b.attach n 0 0; b.commit; '
     'pointer_by 1 0; expect p.enter $enter b * *; p.set_cursor $enter null 0 0; color a 641 360 24 24 808080; d.set_shape $enter 1; '
     'color a 641 360 24 24 ff0000; l.unlock_and_destroy; b.attach null 0 0; b.commit; ipc config cursor.theme default'),
    ('ext_workspace', 'bind m ext_workspace_manager_v1; expect m.workspace_group $g; expect m.workspace_group $h; '
     'expect *.name side; expect m.workspace $w; expect $w.capabilities 1; expect $w.name new; none *.workspace_enter $w; expect m.done; drop; '
     '$w.activate; none *; m.commit; expect $g.workspace_enter $w; expect $w.state 1'),
    ('zwp_text_input', 'bind s wl_seat; bind m zwp_text_input_manager_v3; m.get_text_input t s; expect t.enter a; '
     't.enable; t.set_surrounding_text hello-世界 6 6; t.set_cursor_rectangle 10 20 1 20; t.set_content_type 0 0; t.commit; window b; '
     'expect t.leave a; expect t.enter b; t.disable; t.commit; t.destroy'),
    ('zwp_keyboard_shortcuts_inhibit', 'bind s wl_seat; bind m zwp_keyboard_shortcuts_inhibit_manager_v1; '
     'm.inhibit_shortcuts i a s; expect i.active; s.get_keyboard k; ipc wm --bind a -- sh -c echo>$BOUND; key 30; '
     'expect k.key * * 30 1; hand: modifiers 12; key 1; hand: modifiers 0; expect i.inactive; drop; key 30; ran; '
     'none k.key * * 30 *; i.destroy; ipc wm --unbind a'),
    ('ext_transient_seat: devices and focus of its own', 'bind s wl_seat; s.get_keyboard k; expect k.keymap 1 $map $size; '
     's.get_pointer main; bind m ext_transient_seat_manager_v1; m.create t; expect t.ready *; bind r wl_seat 1; '
     'expect r.capabilities 0; bind p zwlr_virtual_pointer_manager_v1; p.create_virtual_pointer r v; '
     'expect r.capabilities 1; r.get_pointer q; drop; middle a $x $y; v.motion_absolute 1 $x $y 2560 720; v.frame; '
     'expect q.enter * a * *; v.button 2 272 1; v.button 3 272 0; v.frame; expect q.button * 2 272 1; '
     'expect q.button * 3 272 0; bind y zwp_virtual_keyboard_manager_v1; y.create_virtual_keyboard r w; '
     'w.keymap 1 $map $size; expect r.capabilities 3; r.get_keyboard z; expect z.enter * a *; w.modifiers 4 0 0 0; expect z.modifiers * 4 0 0 0; w.key 4 30 1; '
     'expect z.key * 4 30 1; w.key 5 30 0; expect z.key * 5 30 0; none k.*; none main.*; w.destroy; '
     'expect r.capabilities 1; v.destroy; expect r.capabilities 0; t.destroy; none s.*'),
    ('ext_transient_seat: relative motion', 'bind m ext_transient_seat_manager_v1; m.create t; expect t.ready *; bind r wl_seat 1; '
     'bind p zwlr_virtual_pointer_manager_v1; p.create_virtual_pointer r v; expect r.capabilities 1; r.get_pointer q; '
     'bind g zwp_relative_pointer_manager_v1; g.get_relative_pointer d q; v.motion_absolute 1 600 300 2560 720; v.frame; '
     'expect q.enter * a * *; v.motion_absolute 2 610 305 2560 720; v.frame; expect d.relative_motion * * 10.0 5.0 10.0 5.0; drop; '
     'v.motion_absolute 3 610 305 2560 720; v.frame; expect q.frame; none d.*; t.destroy'),
    ('ext_transient_seat: a cursor of its own', 'to a 10 10; ipc config cursor.theme squares; bind s wl_seat; '
     'bind m ext_transient_seat_manager_v1; m.create t; expect t.ready *; bind r wl_seat 1; '
     'bind p zwlr_virtual_pointer_manager_v1; p.create_virtual_pointer r v; r.get_pointer q; middle a $x $y; '
     'v.motion_absolute 1 $x $y 2560 720; v.frame; expect q.enter $enter a * *; color a 640 360 24 24 ff0000; '
     'color a 664 360 24 24 808080; ipc config cursor.size 48; color a 640 360 48 48 ff0000; '
     'q.set_cursor $enter null 0 0; color a 640 360 48 48 808080; ipc config cursor.size 24; '
     'color a 640 360 48 48 808080; ipc config cursor.theme default'),
    ('ext_transient_seat: a press keeps the pointer until the release, and the Overview gives the keyboard back', 'window b; bind s wl_seat; '
     's.get_keyboard k; expect k.keymap 1 $map $size; bind m ext_transient_seat_manager_v1; m.create t; expect t.ready *; bind r wl_seat 1; '
     'bind p zwlr_virtual_pointer_manager_v1; p.create_virtual_pointer r v; r.get_pointer q; middle a $x $y; '
     'v.motion_absolute 1 $x $y 2560 720; bind y zwp_virtual_keyboard_manager_v1; y.create_virtual_keyboard r w; w.keymap 1 $map $size; '
     'r.get_keyboard z; v.button 1 272 1; expect z.enter * a *; drop; v.motion 3 640 0; none q.leave; expect q.motion * 800.0 100.0; '
     'v.button 3 272 0; expect q.button * 3 272 0; expect q.leave * a; expect q.enter * b 160.0 100.0; ipc overview open; expect z.leave * a; '
     'ipc overview close; expect z.enter * a *; w.key 5 30 1; expect z.key * 5 30 1'),
    ('ext_transient_seat: a wheel, a shape of the cursor and both selections', f'{REMOTE}; v.axis 2 0 15; v.frame; expect q.axis 2 0 15.0; '
     'ipc config cursor.theme squares; q.set_cursor $enter null 0 0; color a 640 360 24 24 808080; bind c wp_cursor_shape_manager_v1; c.get_pointer h q; '
     'h.set_shape $enter 1; color a 640 360 24 24 ff0000; ipc config cursor.theme default; v.button 3 272 1; v.button 4 272 0; v.frame; '
     'expect q.button $press * 272 1; bind e wl_data_device_manager; e.get_data_device d r; e.create_data_source x; x.offer text/plain; '
     'd.set_selection x $press; expect d.selection d.*; bind f zwp_primary_selection_device_manager_v1; f.get_device g r; f.create_source y; '
     'y.offer text/plain; g.set_selection y $press; expect g.selection g.*'),
    ('ext_transient_seat: the keyboard settings of a reload', f'{REMOTE}; bind y zwp_virtual_keyboard_manager_v1; '
     'y.create_virtual_keyboard r w; w.keymap 1 $map $size; r.get_keyboard z; expect z.repeat_info 25 600; '
     'reload keyboard.repeat_rate=50,keyboard.repeat_delay_ms=300,keyboard.layout=de; expect z.repeat_info 50 300; reload; expect z.repeat_info 25 600; '
     'none z.keymap; none q.leave; v.button 3 272 1; expect z.enter * a *; w.key 4 30 1; expect z.key * 4 30 1'),
    ('ext_transient_seat: under a lock it reaches nothing, and there is no new one', f'{REMOTE}; bind y zwp_virtual_keyboard_manager_v1; '
     'y.create_virtual_keyboard r w; w.keymap 1 $map $size; r.get_keyboard z; v.button 1 272 1; v.button 1 272 0; expect z.enter * a *; '
     'bind n ext_session_lock_manager_v1; n.lock l; expect q.leave * a; expect l.locked; settle; drop; v.motion 2 10 0; v.motion_absolute 3 $x $y 2560 720; '
     'v.button 4 272 1; v.button 5 272 0; v.axis 6 0 15; v.frame; w.modifiers 4 0 0 0; w.key 7 30 1; w.key 8 30 0; settle; none [qz].*; '
     'm.create u; expect u.denied; none u.ready; l.unlock_and_destroy; expect z.enter * a *; v.motion 9 10 0; v.frame; '
     'expect q.enter * a * *; w.key 9 30 1; expect z.key * 9 30 1'),
    ('ext_transient_seat: sixteen of them', 'bind m ext_transient_seat_manager_v1; '
     + '; '.join(f'm.create t{i}; expect t{i}.ready *' for i in range(16)) + '; m.create last; expect last.denied; t3.destroy; m.create next; expect next.ready *'),
    ('zwlr_virtual_pointer: of one monitor, on both kinds of seat', 'bind s wl_seat; s.get_pointer q; bind o wl_output 1; node a -m HEADLESS-2; '
     'a.top.set_fullscreen null; on a o; buffer n 1280 720; a.attach n 0 0; a.damage 0 0 1280 720; a.commit; bind p zwlr_virtual_pointer_manager_v1; p.create_virtual_pointer_with_output s o v; to a -100 100; drop; '
     'v.motion_absolute 1 1 1 4 4; v.frame; expect q.enter * a 320.0 180.0; bind m ext_transient_seat_manager_v1; m.create t; expect t.ready *; '
     'bind r wl_seat 1; p.create_virtual_pointer_with_output r o w; expect r.capabilities 1; r.get_pointer u; w.motion_absolute 1 1 1 4 4; w.frame; '
     'expect u.enter * a 320.0 180.0'),
    ('wp_commit_timing: a time that is far away holds this window only', 'bind m wp_commit_timing_manager_v1; m.get_timer u a; window b; m.get_timer t b; '
     't.set_timestamp 1000 0 0; b.frame far; b.commit; soon $high $low $nano; u.set_timestamp $high $low $nano; a.frame near; a.commit; '
     'expect near.done *; passed; none far.done'),
    ('xdg_toplevel_drag: a window that opens in the drag goes along, and one that is hidden stays behind', f'{TAKES}; {NEW}; y.attach b.top 20 10; '
     'd.start_drag x a null $press; show b; is b kind floating; box b 620 350 640 432; pointer_by 50 20; box b 670 370 640 432; '
     'b.attach null 0 0; b.commit; b.top.set_app_id b; show b; is b kind tiled; pointer_by 50 20; is b kind tiled; release; expect x.cancelled; y.destroy; is b kind tiled'),
    ('xdg_toplevel_drag: a fullscreen window goes back when the drag is cancelled', f'{TAKES}; window b; b.top.set_fullscreen null; is b kind fullscreen; '
     'y.attach b.top 20 10; d.start_drag x a null $press; is b kind floating; x.destroy; is b kind fullscreen; release; g.destroy; is b kind fullscreen'),
    ('zwlr_output_management: a test changes nothing', f'{HEADS}; configure c 1.5; c.test; expect c.succeeded; '
     'configure d 0.25; d.test; expect d.failed; none $h.*; configure e 1.5; e.apply; expect $h.scale 1.5; '
     'expect m.done $new; expect e.succeeded; configure f 1 $new; f.apply; expect $h.scale 1.0'),
    ('zwlr_output_management: a monitor goes and comes', f'{HEADS}; m.create_configuration c $serial; c.enable_head j $i; '
     'c.disable_head $h; c.apply; expect $h.enabled 0; expect m.done $new; expect c.succeeded; configure d 1 $new; '
     'd.apply; expect $h.enabled 1; expect d.succeeded; is a visible True'),
    ('zwlr_output_management: a mirror has the place where it was, and a client that gives it back chooses none', 'monitors SIGHUP 1; monitors SIGUSR2 2; '
     'ipc monitor HEADLESS-2 --mirror HEADLESS-1; bind m zwlr_output_manager_v1; expect m.head $h; expect $h.position 1280 0; expect m.head $i; expect m.done $serial; m.create_configuration c $serial; c.enable_head j $h; '
     'j.set_scale 1.5; c.enable_head k $i; c.apply; expect c.succeeded; ipc monitor HEADLESS-1 --position 100,0; ipc monitor HEADLESS-2 --mirror off; expect $h.position 1380 0; '
     'ipc monitor HEADLESS-1 --position 0,0; ipc monitor HEADLESS-2 --scale 1'),
    # The other one has moved up meanwhile
    ('zwlr_output_management: a monitor that is on again without a place goes beside the others', 'monitors SIGHUP 1; monitors SIGUSR2 2; monitors SIGUSR2 3; ipc monitor HEADLESS-2 --enabled false; '
     'bind m zwlr_output_manager_v1; expect m.head $h; expect $h.position 1280 0; expect m.head $i; expect m.head $j; expect m.done $serial; m.create_configuration c $serial; '
     'c.enable_head x $h; c.enable_head y $i; c.enable_head z $j; c.apply; expect $i.position 2560 0; expect c.succeeded; monitors SIGHUP 2; ipc monitor HEADLESS-1 --position 0,0'),
    ('zwp_input_method', f'{TYPING}; v.commit_string stale; v.commit 7; v.set_preedit_string x 0 1; v.commit_string 世界; '
     'v.delete_surrounding_text 1 0; v.commit 1; expect t.preedit_string x 0 1; expect t.commit_string 世界; '
     'expect t.delete_surrounding_text 1 0; expect t.done *; none t.*; '
     # the keyboard: a key that the input method got is not for a window, also after it is gone
     's.get_keyboard k; v.grab_keyboard g; drop; key 48; expect g.key * * 48 1; expect g.key * * 48 0; none k.key; '
     'hand: key 30 1; expect g.key * * 30 1; g.release; v.destroy; hand: key 30 0; key 31; none k.key * * 30 *; '
     'expect k.key * * 31 1; expect k.key * * 31 0'),
    ('zwp_input_method: the focus goes', f'{TYPING}; window b; expect t.leave a; expect v.deactivate; '
     'v.commit_string lost; v.commit 1; none t.commit_string'),
    ('zwp_input_method: its popup is at the text, also when a shadow is cut off, and as private as the window', f'{TYPING}; node a -t floating; '
     'a.commit; buffer shade 340 220 ff00ff00; a.xdg.set_window_geometry 20 20 300 180; a.attach shade 0 0; a.commit; '
     'size a 300 180; surface b; v.get_input_popup_surface p b; buffer red 40 40 ffff0000; b.attach red 0 0; b.commit; '
     't.set_cursor_rectangle 10 20 1 20; t.commit; color a -10 20 40 40 ff0000; '
     'ipc rule -a a private=hide; color a -10 20 40 40 000000; unrule; color a -10 20 40 40 ff0000'),
    ('zwp_input_method: its popup stays on the monitor, and a lock hides it', f'{TYPING}; surface b; v.get_input_popup_surface p b; buffer red 40 40 ffff0000; '
     'b.attach red 0 0; b.commit; to a 5 5; t.set_cursor_rectangle 790 430 1 20; t.commit; color a 1240 650 40 40 ff0000; buffer all 1400 800 ffff0000; b.attach all 0 0; '
     'b.damage 0 0 1400 800; b.commit; color a 0 40 1280 680 ff0000; bind n ext_session_lock_manager_v1; n.lock l; expect v.deactivate; expect l.locked; '
     'color a 0 0 1280 720 000000; b.commit; settle; color a 0 0 1280 720 000000; l.unlock_and_destroy; expect t.enter a'),
    ('zwp_input_method: the kind of the text, the modifiers, and no second one', f'{TYPING}; t.disable; t.commit; t.enable; t.set_content_type 2 6; t.commit; expect v.content_type 2 6; '
     'expect v.done; i.get_input_method s w; expect w.unavailable; none v.unavailable; s.get_keyboard k; v.grab_keyboard g; drop; hand: modifiers 1; '
     'expect g.modifiers * 1 0 0 0; none k.modifiers; hand: modifiers 0; expect g.modifiers * 0 0 0 0; w.commit_string stolen; w.commit 0; none t.commit_string'),
    ('the keys of the text consoles are for no window', 'bind s wl_seat; s.get_keyboard k; hand: modifiers 12; drop; key 59; key 88; settle; none k.key; '
     'ipc config session.vt_switching false; key 59; expect k.key * * 59 1; hand: modifiers 0; ipc config session.vt_switching true'),
]

# A panel at the left of the first monitor, from the top to the bottom.
SIDE = 'surface p; layers.get_layer_surface p.xdg p null 2 p; p.xdg.set_size 100 0; p.xdg.set_anchor 7; show p 100 640'
MISUSES = [
    ('wp_viewporter', 'bind m wp_viewporter; m.get_viewport v a; v.set_source 1 1 -2 4; error wp_viewport 0'),
    ('wp_viewporter: twice', 'bind m wp_viewporter; m.get_viewport v a; m.get_viewport w a; error wp_viewporter 0'),
    ('wp_fractional_scale: twice', 'bind m wp_fractional_scale_manager_v1; m.get_fractional_scale v a; '
     'm.get_fractional_scale w a; error wp_fractional_scale_manager_v1 0'),
    ('wp_alpha_modifier: twice', 'bind m wp_alpha_modifier_v1; m.get_surface v a; m.get_surface w a; '
     'error wp_alpha_modifier_v1 0'),
    ('wp_content_type: twice', 'bind m wp_content_type_manager_v1; m.get_surface_content_type v a; '
     'm.get_surface_content_type w a; error wp_content_type_manager_v1 0'),
    ('wp_tearing_control: twice', 'bind m wp_tearing_control_manager_v1; m.get_tearing_control v a; '
     'm.get_tearing_control w a; error wp_tearing_control_manager_v1 0'),
    ('zxdg_decoration: twice', f'{UNMAPPED}; bind m zxdg_decoration_manager_v1; m.get_toplevel_decoration v b.top; '
     'm.get_toplevel_decoration w b.top; error zxdg_decoration_manager_v1 1'),
    ('zxdg_decoration: of a window with content', 'bind m zxdg_decoration_manager_v1; '
     'm.get_toplevel_decoration v a.top; error zxdg_decoration_manager_v1 0'),
    ('wp_cursor_shape: no such shape', 'bind s wl_seat; s.get_pointer p; bind m wp_cursor_shape_manager_v1; '
     'm.get_pointer c p; to a 640 360; expect p.enter $enter a * *; c.set_shape $enter 99; '
     'error wp_cursor_shape_device_v1 1'),
    ('zwlr_layer_shell: a popup of a bar', 'bar b; surface p; wm.get_xdg_surface p.xdg p; wm.create_positioner k; k.set_size 40 40; '
     'k.set_anchor_rect 0 0 10 10; p.xdg.get_popup p.pop null k; b.xdg.get_popup p.pop; show p 40 40; expect p.pop.configure * * 40 40; '
     'none p.pop.popup_done'),
    ('zwlr_layer_shell: another bar is no news for the first one', 'bar b; drop; bar c 20; expect c.xdg.configure; none [bcp].xdg.configure; c.commit; none [bcp].xdg.configure'),
    ('zwlr_layer_shell: a side panel gets each new size once', f'bar b; {SIDE}; drop; bar c 20; expect p.xdg.configure; none [bcp].xdg.configure; '
     'c.xdg.destroy; expect p.xdg.configure; none [bcp].xdg.configure'),
    ('zwlr_layer_shell: a client that sets something gets an answer, also an equal size', f'bar b; {SIDE}; drop; '
     'p.xdg.set_size 100 0; p.commit; none [bcp].xdg.configure; p.xdg.set_anchor 11; p.commit; expect p.xdg.configure; none [bcp].xdg.configure; '
     'p.xdg.set_size 120 0; p.commit; expect p.xdg.configure; none [bcp].xdg.configure; b.xdg.set_margin 0 3 0 3; b.commit; expect b.xdg.configure; none [bcp].xdg.configure'),
    ('zwlr_layer_shell: hidden and shown again', 'bar b; bar c 20; b.attach null 0 0; b.commit; drop; b.commit; expect b.xdg.configure; none [bcp].xdg.configure; '
     'b.attach b.buffer 0 0; b.commit; none [bcp].xdg.configure'),
    ('zwlr_layer_shell: a new scale and back', 'bar b; drop; ipc monitor HEADLESS-1 --scale 2; ipc monitor HEADLESS-1 --scale 1; expect b.xdg.configure; '
     'expect b.xdg.configure; none [bcp].xdg.configure'),
    ('zwlr_layer_shell: the other monitor goes and comes back', 'bar b; drop; monitors SIGHUP 1; monitors SIGUSR2 2; none [bcp].xdg.configure'),
    ('wp_security_context: what a sandbox does not get', 'sandbox ' + ' '.join(PRIVILEGED)),
    ('zwlr_layer_shell: no such layer', 'surface b; bind m zwlr_layer_shell_v1; m.get_layer_surface l b null 9 x; '
     'error zwlr_layer_shell_v1 1'),
    ('xdg_positioner: no size', 'wm.create_positioner q; q.set_size 0 5; error xdg_positioner 0'),
    ('wp_fifo: twice', 'bind m wp_fifo_manager_v1; m.get_fifo v a; m.get_fifo w a; error wp_fifo_manager_v1 0'),
    *[(f'wp_fifo: {ask} of a surface that is gone', 'bind m wp_fifo_manager_v1; surface b; m.get_fifo f b; b.destroy; '
       f'f.{ask}; error wp_fifo_v1 0') for ask in ('set_barrier', 'wait_barrier')],
    ('wp_commit_timing: twice', 'bind m wp_commit_timing_manager_v1; m.get_timer v a; m.get_timer w a; error wp_commit_timing_manager_v1 0'),
    ('wp_commit_timing: no such time', 'bind m wp_commit_timing_manager_v1; m.get_timer t a; t.set_timestamp 0 1 1000000000; error wp_commit_timer_v1 0'),
    ('wp_commit_timing: two times for a commit', 'bind m wp_commit_timing_manager_v1; m.get_timer t a; t.set_timestamp 0 1 1; t.set_timestamp 0 1 1; '
     'error wp_commit_timer_v1 1'),
    ('wp_commit_timing: of a surface that is gone', 'bind m wp_commit_timing_manager_v1; surface b; m.get_timer t b; b.destroy; t.set_timestamp 0 1 1; '
     'error wp_commit_timer_v1 2'),
    ('xdg_toplevel_drag: a source for two', f'{TAKES}; release; g.get_xdg_toplevel_drag z x; error xdg_toplevel_drag_manager_v1 0'),
    ('xdg_toplevel_drag: two windows', f'{TAKES}; release; y.attach a.top 0 0; y.attach a.top 0 0; error xdg_toplevel_drag_v1 0'),
    ('xdg_toplevel_drag: it ends before the drag', f'{TAKES}; release; y.destroy; error xdg_toplevel_drag_v1 1'),
    ('xdg_toplevel_drag: its source is no selection', f'{TAKES}; release; d.set_selection x $press; error wl_data_source 1'),
    ('zwlr_output_management: no monitor left', f'{HEADS}; m.create_configuration c $serial; c.disable_head $h; c.disable_head $i; c.apply; expect c.failed; '
     'none $h.enabled 0; is a visible True'),
    ('zwlr_layer_shell: a monitor that is a mirror since the client bound it', 'bind o wl_output 1; ipc monitor HEADLESS-2 --mirror HEADLESS-1; surface b; '
     'bind l zwlr_layer_shell_v1; l.get_layer_surface b.xdg b o 2 x; b.xdg.set_size 0 40; b.xdg.set_anchor 13; b.xdg.set_exclusive_zone 40; show b 1280 40; '
     'box a 0 40 1280 680; ipc monitor HEADLESS-2 --mirror off; settle; box a 0 40 1280 680'),
    ('xdg_wm_dialog: twice', 'bind m xdg_wm_dialog_v1; m.get_xdg_dialog v a.top; m.get_xdg_dialog w a.top; '
     'error xdg_wm_dialog_v1 0'),
    ('zwlr_output_power: no such mode', 'bind o wl_output; bind m zwlr_output_power_manager_v1; m.get_output_power p o; '
     'p.set_mode 7; error zwlr_output_power_v1 1'),
    ('xdg_surface: content before the configure', 'surface b; wm.get_xdg_surface x b; x.get_toplevel t; '
     'buffer c 9 9; b.attach c 0 0; b.commit; error xdg_surface 3'),
    ('wl_surface: two roles', 'bind c wl_subcompositor; surface b; c.get_subsurface u a b; error wl_subcompositor 0'),
]


DRAW = 'b.attach {0} 0 0; b.damage 0 0 9999 9999; b.commit'
CHILD = 'b.top.set_parent a.top'
SHOWN = 'buffer n 640 720; ' + DRAW.format('n')
# The child chooses its size again, and floats in the middle at that size
FLOATS = 'expect b.top.configure 0 0 *; buffer n 80 60; ' + DRAW.format('n') + '; box b 600 330 80 60; is b kind floating; is b focused True'

WINDOWS = [
    # fullscreen
    ('fullscreen, asked twice', 'a.top.set_fullscreen null; a.top.set_fullscreen null; is a kind fullscreen; '
     'expect a.top.configure 1280 720 *2*; a.top.unset_fullscreen; a.top.unset_fullscreen; is a kind tiled'),
    ('fullscreen on another monitor: a taskbar moves the window, its client does not', f'{TOPLEVEL}; bind o wl_output; '
     'bind q wl_output 1; a.top.set_fullscreen q; on a o; $t.set_fullscreen q; on a q; a.top.set_fullscreen o; on a q; '
     '$t.set_fullscreen o; on a o; a.top.unset_fullscreen; is a kind tiled'),
    ('fullscreen before it opens', f'{NEW}; b.top.set_fullscreen null; show b; is b kind fullscreen; '
     'b.top.unset_fullscreen; is b kind tiled'),
    # maximize: a tile keeps its place, and a state that the user sets ends it
    ('maximize of a tile', 'keep a; drop; a.top.set_maximized; expect a.top.configure * * 4,5,6,7,8; back a; '
     'a.top.set_fullscreen null; a.top.set_maximized; a.top.unset_fullscreen; back a'),
    ('maximize of a float', 'node a -t floating; keep a; drop; a.top.set_maximized; expect a.top.configure 1280 720 1,4; '
     'a.top.set_maximized; moved a; a.top.set_fullscreen null; a.top.unset_fullscreen; expect a.top.configure * * 1,4; '
     'a.top.unset_maximized; expect a.top.configure * * 4; back a'),
    *[(f'maximized, then {state} by the user', f'node a -t {state}; keep a; node a -t floating; a.top.set_maximized; '
       f'node a -t {state}; a.commit; drop; ipc config border_width 1; ipc config border_width 0; is a kind {state}; {back}')
      for state, back in (('floating', 'back a'), ('tiled', 'back a'), ('pseudo_tiled', 'sync'), ('fullscreen', 'sync'))],
    ('maximized before it opens', f'{NEW}; b.top.set_maximized; show b; is b kind tiled; none b.top.*1,*'),
    ('maximized before it opens, and floating by a rule', NEW.replace('b', 'float') + '; '
     'float.top.set_maximized; show float; is float kind floating; expect float.top.configure * * 4'),
    ('minimize', 'a.top.set_minimized; is a visible False; ipc subspace -f other; ipc subspace -f home; '
     'is a visible False; node a -f; is a visible True'),
    ('a minimized window that comes again, and does not get the focus', 'a.top.set_minimized; expect a.top.configure * * *9; '
     f'ipc rule -a b workspace=side; {GONE.format("a", "b")}; drop; show a; settle; none a.top.configure * * *9; is b visible True; a.top.set_minimized; '
     'is b visible False; unrule'),
    ('a minimized window that a command shows, without the focus', 'window b; a.top.set_minimized; expect a.top.configure * * *9; node a -g minimized=off; '
     'expect a.top.configure * * *8; is b focused True; a.top.set_minimized; is a visible False'),
    ('a window that comes again has no effect of its old rule', f'ipc rule -a b opacity=0.5; {GONE.format("a", "b")}; show a; '
     f'color b 500 280 40 40 404040; {GONE.format("a", "a")}; show a; color a 500 280 40 40 808080; unrule'),
    ('a taskbar maximizes a tile, which keeps its place, also under fullscreen', f'{TOPLEVEL}; window b; '
     'node a -f; keep b; $t.set_maximized; is a maximized True; is b visible False; is a kind tiled; a.top.set_fullscreen null; '
     '$t.unset_maximized; is a maximized False; back b; a.top.unset_fullscreen; back b'),
    ('a taskbar shows a window that the hidden flag hides', f'{TOPLEVEL}; node a -g minimized=on; '
     'is a visible False; $t.activate s; is a visible True; is a focused True; flags a'),
    ('a taskbar does not close a locked window', f'{TOPLEVEL}; node a -g protected=on; $t.close; none a.top.close; '
     'node a -g protected=off; $t.close; expect a.top.close'),
    ('a kill of a window whose process is gone', 'orphan b; node b -k; box a 0 0 1280 720; is a focused True'),
    # a child floats. GTK gives a parent of another process just after the first frame, or later
    ('a child', f'{NEW}; {CHILD}; show b 80 60; box b 600 330 80 60; is b kind floating; is b focused True'),
    ('a parent just after the first frame', f'{NEW}; show b 80 60; {CHILD}; {FLOATS}'),
    ('a parent after the child has the size of its tile', f'{NEW}; show b 80 60; expect b.top.configure 640 720 *; '
     f'buffer t 200 100; {DRAW.format("t")}; {CHILD}; {FLOATS}'),
    ('a parent after the child filled its tile', f'{NEW}; show b 640 720; {CHILD}; {FLOATS}'),
    ('a parent after a key: the child stays in its tile', f'{NEW}; show b; b.frame f; b.commit; expect f.done *; key 30; {CHILD}; sync; '
     'is b kind tiled; box b 640 0 640 720'),
    ('a parent after a command: the child stays in its tile', f'{NEW}; show b; node b -r 0.7; {CHILD}; sync; is b kind tiled; '
     'box b 384 0 896 720'),
    ('a child that grows over the monitor', f'{NEW}; {CHILD}; show b 80 60; buffer n 1500 900; {DRAW.format("n")}; box b 0 0 1280 720; '
     'is b kind floating'),
    # dialogs
    ('a dialog floats once it is modal', f'{DIALOG}; is a kind tiled; d.unset_modal; is a kind tiled; d.set_modal; '
     'is a kind floating; d.unset_modal; d.destroy'),
    ('a modal dialog takes the keyboard from its own window only, and no workspace comes for it', f'window b; node a -w other; {DIALOG}; d.set_modal; '
     'is b focused True; is a visible False; flags a urgent; d.unset_modal; a.top.set_parent b.top; node a -w home; node b -f; d.set_modal; '
     'is a focused True; flags a'),
    # activation
    ('a token with a click', f'bind x xdg_activation_v1; {PRESS}; ' + TOKEN.format('t') + '; ipc subspace -f other; '
     'x.activate $token a; is a focused True; ipc subspace -f other; x.activate $token a; is a focused False'),
    ('a token without one', 'bind x xdg_activation_v1; x.get_activation_token t; t.commit; expect t.done $token; '
     'ipc subspace -f other; x.activate $token a; is a focused False; flags a urgent; node a -f; flags a'),
    ('a token without one, of the window that has the focus', 'bind x xdg_activation_v1; x.get_activation_token t; '
     't.commit; expect t.done $token; x.activate $token a; flags a'),
    ('a token for a new window under a fullscreen one', f'bind x xdg_activation_v1; {PRESS}; '
     + TOKEN.format('t') + f'; node a -t fullscreen; {NEW}; x.activate $token b; show b; is a focused True; '
     'is b visible True; flags b urgent'),
    # activated, 4, is in the first configure of a window that will get the focus, and in no other: each new state is a picture more
    ('a new window gets the focus', f'{NEW}; b.commit; expect b.top.configure 640 720 4,5,6,7,8; {SHOWN}; is b focused True; none b.top.configure'),
    *[(f'a new window does not get the focus: {why}', f'{before}; {NEW}; b.commit; expect b.top.configure * * 5,6,7,8; {SHOWN}; is b focused False; '
       f'none b.top.configure * * *4*; {after}') for why, before, after in (
           ('a rule', 'ipc rule -a b workspace=side', 'unrule'), ('under fullscreen', 'a.top.set_fullscreen null', 'sync'),
           ('a picker', 'bar bar; bar.xdg.set_keyboard_interactivity 1; bar.commit', 'sync'))],
    ('a new window does not get the focus after all', f'{NEW}; b.commit; expect b.top.configure * * 4,5,6,7,8; a.top.set_fullscreen null; {SHOWN}; '
     'is b focused False; expect b.top.configure * * 5,6,7,8'),
    ('a window with the focus comes again, without it', f'ipc rule -a b workspace=side; {GONE.format("a", "b")}; drop; a.commit; '
     'expect a.top.configure * * 5,6,7,8; unrule'),
    ('a dialog of a window in the scratchpad stays hidden with it', f'ipc scratchpad move; {NEW}; {CHILD}; b.commit; {SHOWN}; is b focused False; none b.top.configure * * *4*'),
    # attention
    ('the bell', 'bind m xdg_system_bell_v1; window b; m.ring a; flags a urgent; node a -f; flags a'),
    ('a rule silences the bell', 'ipc rule -a a activation=off; bind m xdg_system_bell_v1; window b; m.ring a; settle; flags a; unrule'),
    ('a click ends it', 'window b; node a -g urgent=on; to a 10 10; press; release; flags a'),
    ('the focus again ends it', 'node a -g urgent=on; flags a urgent; node a -f; flags a'),
    ('a workspace list tells of it', 'bind m ext_workspace_manager_v1; window b; drop; node a -g urgent=on; '
     'expect *.state 3; node a -f; expect *.state 1'),
    ('its border', 'ipc config border_width 4; ipc config urgent_border_color #e5533d; window b; node a -g urgent=on; '
     'color a 1 300 2 2 e5533d; node a -f; ipc config border_width 0'),
    # under a fullscreen window
    ('a new window under a fullscreen one gets no keyboard, whatever its rule says', 'window hidden; is a focused True; '
     'node a -t fullscreen; window b; is a focused True; window float; is a focused True; window full; '
     'is full focused True; node b -f; is b focused True'),
    ('a dialog of the fullscreen window does', 'node a -t fullscreen; window full; ' + NEW + '; b.top.set_parent full.top; '
     'show b; is b focused True'),
    # popups
    ('a popup at the edge turns to stay on the monitor', f'{NEW}; b.top.set_fullscreen null; show b 1280 720; ' + EDGE
     + '; popup c b q 240 160; expect c.pop.configure 1028 548 240 160; c.pop.reposition q 42; '
     'expect c.pop.repositioned 42; color b 1030 550 200 100 808080'),
    ('a popup that slid at the edge goes back when its window moves away', 'wm.create_positioner q; q.set_size 240 160; q.set_anchor_rect 600 0 8 8; '
     'q.set_gravity 8; q.set_constraint_adjustment 1; node a -t floating; node a -v 300 0; popup c a q 240 160; expect c.pop.configure $slid * 240 160; '
     'node a -v -600 0; expect c.pop.configure 604 4 240 160'),
    ('a popup whose parent has lost its role, and one that comes again', EDGE + '; ' + CORNER + '; popup c a q 240 160; '
     'popup n c k 40 40; n.pop.destroy; c.pop.destroy; n.xdg.get_popup n.gone c.xdg k; n.gone.destroy; c.attach null 0 0; n.attach null 0 0; '
     'c.xdg.get_popup c.pop a.xdg q; show c 240 160; n.xdg.get_popup n.pop c.xdg k; show n 40 40; expect n.pop.configure *'
     ' * 40 40'),
    *[(f'a window moves with a popup of version {version}: {what}', f'node a -t floating; {EDGE}; surface c; bind old xdg_wm_base 0 {version}; '
       f'old.get_xdg_surface c.xdg c; c.xdg.get_popup c.pop a.xdg q; show c 240 160; drop; node a -v 100 0; settle; {see}')
      for version, what, see in ((2, 'it gets one size only', 'none c.pop.configure'), (3, 'it gets its place again', 'expect c.pop.configure * * 240 160'))],
    ('a column that was out of view is a dialog now, and has a menu', f'ipc subspace -l columns; window b; window c; is a visible False; {GONE.format("a", "a")}; '
     f'a.top.set_parent c.top; show a 80 60; {CORNER}; popup n a k 40 40; buffer red 40 40 ffff0000; n.attach red 0 0; n.damage 0 0 40 40; n.commit; '
     'color a 4 4 30 30 ff0000; ipc subspace -l tree'),
    # the content in its box
    *[(f'{state}: the content keeps its size, and a float takes it', f'node a -t {state}; a.commit; '
       'buffer shade 340 220 ff00ff00; a.xdg.set_window_geometry 20 20 300 180; bind c wl_subcompositor; surface b; '
       'c.get_subsurface u b a; u.set_position 20 20; buffer red 300 180 ffff0000; b.attach red 0 0; b.commit; '
       f'a.attach shade 0 0; a.damage 0 0 340 220; a.commit; {see}')
      for state, see in (('tiled', 'color a 490 270 300 180 ff0000'),
                         ('floating', 'color a 0 0 300 180 ff0000; around a 00ff00'))],
    ('a float takes the size of its content, also with a new state on its way', 'window b; node a -t floating; node a -f; '
     'a.commit; buffer c 200 100; a.attach c 0 0; a.damage_buffer 0 0 200 100; node b -f; a.commit; size a 200 100'),
    ('a new size', 'drop; window b; expect a.top.configure 640 720 *; node a -t floating; drop; '
     'node a -z right 40 0; expect a.top.configure 680 432 *'),
    ('a client that answers with its old picture first: the last size of the user counts', 'node a -t floating; buffer o 640 432; '
     'buffer n 680 432; a.attach o 0 0; a.damage 0 0 640 432; a.commit; box a 320 144 640 432; drop; node a -z right 40 0; '
     'expect a.top.configure 680 432 *; a.commit; box a 320 144 640 432; node a -z right -40 0; a.attach n 0 0; a.damage 0 0 680 432; a.commit; '
     'expect a.top.configure 640 432 *; a.attach o 0 0; a.damage 0 0 640 432; a.commit; box a 320 144 640 432; node a -z right 40 0; '
     'expect a.top.configure 680 432 *; a.commit; settle; node a -v 10 0; none a.top.configure; '
     'a.attach n 0 0; a.damage 0 0 680 432; a.commit; box a 330 144 680 432; node a -t fullscreen; node a -t floating; box a 330 144 680 432'),
    ('a client that always draws the same', 'node a -t floating; buffer s 200 100; a.attach s 0 0; a.damage 0 0 200 100; a.commit; '
     'box a 540 310 200 100; drop; node a -z right 300 0; expect a.top.configure 500 100 *; a.commit; settle; box a 540 310 200 100; '
     'node a -z right -300 0; a.commit; node a -v 100 0; node a -t tiled; box a 0 0 1280 720; node a -t floating; a.commit; box a 640 310 200 100; drop; '
     'node a -z right -37 0; expect a.top.configure 163 100 *; a.commit; settle; box a 640 310 200 100'),
    ('a client that cannot be so small: the box is not smaller than its picture, also in small steps', 'node a -t floating; buffer o 640 432; '
     'buffer m 300 432; a.attach o 0 0; a.damage 0 0 640 432; a.commit; box a 320 144 640 432; drop; node a -z right -340 0; expect a.top.configure 300 432 *; a.attach m 0 0; a.damage 0 0 300 432; a.commit; '
     'box a 320 144 300 432; ' + ''.join(f'node a -z right -20 0; expect a.top.configure {ask} 432 *; a.commit; settle; box a 320 144 300 432; '
                                         for ask in (280, 260, 240)) +
     'a.top.set_min_size 300 200; a.commit; node a -z bottom 0 -300; expect a.top.configure * 132 *; settle; box a 320 144 300 200'),
    ('one that only shows its old picture first can be smaller', 'node a -t floating; buffer o 640 432; buffer m 300 432; a.attach o 0 0; a.damage 0 0 640 432; a.commit; '
     'box a 320 144 640 432; drop; node a -z right -340 0; expect a.top.configure 300 432 *; a.commit; settle; a.attach m 0 0; a.damage 0 0 300 432; a.commit; box a 320 144 300 432; '
     'node a -z right -50 0; settle; box a 320 144 250 432'),
    ('a tile that floated before floats there again, also after a visit to a smaller monitor', 'node a -t floating; node a -v 100 40; '
     'node a -z right -80 0; box a 420 184 560 432; node a -t tiled; box a 0 0 1280 720; node a -t floating; box a 420 184 560 432; '
     'ipc monitor HEADLESS-2 --mode 640x360; node a -t tiled; node a -m HEADLESS-2; node a -t floating; box a 1350 0 560 360; '
     'node a -t tiled; node a -m HEADLESS-1; node a -g sticky=on; box a 420 184 560 432; ipc monitor HEADLESS-2 --mode 1280x720'),
    # a client that is smaller than its monitor in fullscreen: red is the window behind it
    *[(f'black around a small fullscreen window: scale {scale}, {turn}, {width}x{height}', f'ipc monitor HEADLESS-1 --scale {scale} --transform {turn}; measure; '
       f'{BEHIND}; node a -t fullscreen; to a {width // 2} {height // 2}; color a 9 9 40 40 ff0000; a.commit; color a 0 0 {width} {y} 000000; color a {width - 1} 0 1 {height} 000000; '
       f'color a 0 {y + 201} {width} {height - y - 201} 000000; color a {x + 1} {y + 1} 99 80 808080; to a 5 5; press; release; settle; is a focused True; '
       f'node a -t floating; color b 60 60 9 9 ff0000; ipc monitor HEADLESS-1 --scale 1 --transform normal; measure')
      for scale, turn, width, height in ((1, 'normal', 1280, 720), (1.25, '90', 576, 1024), (1.5, 'normal', 853, 480), (1.75, 'normal', 731, 411), (2, '270', 360, 640))
      for x, y in [((width - 320) // 2, (height - 200) // 2)]],
    ('black around a small fullscreen window: underscan, one column, a full size', f'underscan 40 30 45 50; {BEHIND}; node a -t fullscreen; to a 640 360; color a 9 9 40 40 ff0000; a.commit; '
     'color a 0 0 1195 200 000000; underscan 0 0 0 0; a.commit; color a 0 0 1280 200 000000; buffer n 1279 720; a.attach n 0 0; a.damage 0 0 1280 720; a.commit; '
     'color a 1279 0 1 720 000000; buffer s 640 360 80808080; buffer h 1280 720 80808080; a.attach h 0 0; a.damage 0 0 1280 720; a.commit; color a 0 0 1280 300 ff8080; '
     'buffer w 1279 719; a.attach w 0 0; a.damage 0 0 1280 720; a.commit; color a 0 719 1280 1 000000; bind m wp_viewporter; m.get_viewport v a; '
     'v.set_destination 1280 720; a.attach s 0 0; a.damage 0 0 1280 720; a.commit; color a 0 0 1280 300 ff8080'),
    # the space of a monitor
    ('underscan', 'underscan 40 30 45 50; box a 40 30 1195 640; bar bar; box a 40 70 1195 600; bar.xdg.destroy; '
     'node a -t fullscreen; box a 40 30 1195 640; underscan 60 30 45 50; box a 60 30 1175 640; underscan 0 0 0 0; '
     'box a 0 0 1280 720; refused config -m HEADLESS-1 underscan.left -5; '
     'refused config -m HEADLESS-1 underscan.left junk; box a 0 0 1280 720'),
    ('a pseudo-tiled window keeps its floating size in its tile', 'node a -t pseudo_tiled; box a 320 144 640 432; '
     'node a -t tiled; box a 0 0 1280 720; node a -t floating; node a -z right -240 0; box a 320 144 400 432; '
     'node a -t pseudo_tiled; box a 440 144 400 432; ipc subspace -l monocle; box a 440 144 400 432; ipc subspace -l tree; '
     'window b; box a 120 144 400 432; box b 640 0 640 720'),
    ('underscan moves a floating window only for as long as it lasts', 'node a -t floating; box a 320 144 640 432; '
     'underscan 400 0 0 0; box a 400 144 640 432; underscan 0 0 0 0; box a 320 144 640 432'),
    # who has the keyboard
    ('an empty cell beside the window', 'ipc subspace --add-spacer focused; ipc node -f biggest.~window; '
     'ipc subspace -f spare; is a focused False; ipc subspace -f home; is a focused True; ipc monitor -f next; '
     'ipc subspace -f home; is a focused True'),
    # The other window floats, so the pointer is on the empty monitor when the game is gone
    ('a game with a pointer lock and a hidden cursor goes to another monitor, and the focus does not', 'bind s wl_seat; '
     's.get_pointer p; bind m zwp_pointer_constraints_v1; ipc config cursor.theme squares; window float; box float 480 260 320 200; '
     'node a -f; buffer n 1280 720; a.attach n 0 0; a.damage 0 0 1280 720; a.commit; to a 100 100; expect p.enter $enter a * *; p.set_cursor $enter null 0 0; m.lock_pointer l a p null 2; '
     'expect l.locked; color a 100 100 24 24 808080; node a -m HEADLESS-2; expect l.unlocked; expect p.leave * a; '
     'is float focused True; is a focused False; color float -380 -160 24 24 ff0000; pointer_by 50 0; color float -330 -160 24 24 ff0000; '
     'none l.locked; node a -f; to a 100 100; expect l.locked; ipc config cursor.theme default'),
    ('a picker has the keyboard until it lets it go, then the window that a taskbar asked for', f'{TOPLEVEL}; '
     's.get_keyboard k; bar bar; bar.xdg.set_keyboard_interactivity 1; bar.commit; expect k.enter * bar *; '
     'node a -w HEADLESS-1/other; $t.activate s; none k.leave; none k.enter; bar.xdg.set_keyboard_interactivity 0; bar.commit; '
     'expect k.enter * a *; is a visible True; is a focused True'),
    ('a launcher that waits draws no frames', 'bar bar; bar.xdg.set_keyboard_interactivity 1; bar.commit; drawn; bar.commit; bar.commit; drawn 0'),
    ('a client does not close', 'ipc node -c; expect a.top.close; is a visible True'),
]

PEN = ('ipc config cursor.theme squares; to a 10 10; bind s wl_seat; bind m zwp_tablet_manager_v2; m.get_tablet_seat ts s; '
       'fake pen in .25 .5; ')
# An animation of ten minutes, and a fade of a hundred, whose color stays the same for 6 s. The clock of the shim ends them (fake_input.c).
SLOW = 'bind s wl_seat; s.get_pointer p; ipc config animation.profile slow; {0}; ipc config animation.profile none; drop'
FRAME = '{0}.frame done; {0}.damage 0 0 9 9; {0}.commit; expect done.done *'  # until then a commit shows it at full size
LATER = 'fake clock 601; ' + FRAME
ANIMATIONS = [
    ('a window opens: only its content takes the pointer', SLOW.format('window b 100 100') + '; '
     'to b 180 200; none p.*; to b 320 360; expect p.enter * b * *; ' + LATER.format('b') + '; press; release; '
     'expect p.button * * 272 1; expect p.button * * 272 0; none p.leave'),
    ('a dialog that moved and comes again opens at its place', f'{NEW}; b.top.set_min_size 80 60; b.top.set_max_size 80 60; show b 80 60; to a 10 10; node b -v 300 100; '
     f'color b 0 0 80 60 808080; {GONE.format("b", "b")}; ' + SLOW.format('show b 80 60') + '; box b 600 330 80 60; color b 300 100 80 60 000000'),
    ('a window closes while it fades in: it goes on from there, with the alpha of its client', f'node a -w other; {NEW}; bind m wp_alpha_modifier_v1; '
     'm.get_surface s b; s.set_multiplier 2147483647; ipc config animation.profile fades; show b; color a 500 280 40 40 131313; b.top.destroy; settle; '
     'color a 500 280 40 40 131313; fake clock 6001; color a 500 280 40 40 000000; ipc config animation.profile none'),
    ('a workspace that goes and comes in the middle of its fade', 'ipc subspace -f other; ipc config animation.profile fades; ipc subspace -f home; '
     'color a 500 280 40 40 262626; ipc subspace -f other; settle; color a 500 280 40 40 262626; ipc subspace -f home; settle; '
     'color a 500 280 40 40 262626; fake clock 6001; color a 500 280 40 40 808080; ipc config animation.profile none'),
    ('a bar opens: a point in the picture is that point in the bar', SLOW.format('bar bar') + '; '
     + FRAME.format('bar') + '; move 640 20; expect p.enter * bar 640.* 20.*; move 330 12; expect p.motion * [12]?.* [45].*; press; release; '
     'expect p.button * * 272 1'),
    ('a bar fades in to the alpha of its client', 'surface bar; bind layers zwlr_layer_shell_v1; layers.get_layer_surface bar.xdg bar null 2 bar; '
     'bar.xdg.set_size 0 40; bar.xdg.set_anchor 13; bind m wp_alpha_modifier_v1; m.get_surface s bar; s.set_multiplier 2147483647; node a -w other; '
     'ipc config animation.profile fades; show bar 1280 40; fake clock 6001; color a 100 10 20 20 404040; ipc config animation.profile none'),
    ('black around a small fullscreen window, over the blur of the wallpaper, also when an animation ends', 'bar w 720 0; w.xdg.set_exclusive_zone 0; '
     'buffer r 1280 720 ffff0000; w.attach r 0 0; w.damage 0 0 1280 720; w.commit; ipc config blur.enabled true; ipc rule -a a opacity=0.5 blur=on blur_xray=on; '
     'move 640 360; node a -t floating; a.commit; settle; ipc config animation.profile slow; drop; node a -t fullscreen; '
     'expect a.top.configure 1280 720 *; a.commit; settle; fake clock 601; color a 0 0 1280 200 000000; ipc config animation.profile none; unrule; '
     'ipc config blur.enabled false'),
    ('another bar moves one that opens', SLOW.format('bar bar') + '; bar push; ' + LATER.format('bar')
     + '; move 100 60; expect p.enter * bar 100.0 20.0; move 100 20; expect p.enter * push 100.0 20.0'),
    ('a change of the settings keeps the layout that the user chose, while there is one with this number', 'bind s wl_seat; s.get_keyboard k; '
     'ipc config keyboard.layout us,de; fake keys plug; fake keys layout 1; key 30; drop; fake keys layout 0; fake keys layout 1; '
     'expect k.modifiers * 0 0 0 1; drop; ipc config keyboard.repeat_rate 30; expect k.keymap * * *; expect k.modifiers * 0 0 0 1; drop; '
     'ipc config keyboard.layout us; expect k.keymap * * *; none k.modifiers * 0 0 0 1; fake keys unplug'),
    ('wl_touch: the events of one moment end with a frame', 'bind s wl_seat; s.get_touch t; fake panel HEADLESS-1; fake touch down 7 .5 .5; '
     'fake touch down 8 .5 .6; none t.frame; fake touch frame; expect t.down * * a 7 * *; expect t.down * * a 8 * *; expect t.frame; fake touch up 7; '
     'fake touch up 8; fake touch frame; expect t.up * * 8; expect t.frame'),
    ('zwp_tablet: the cursor of the pen', PEN + 'expect ts.tool_added $tool; expect $tool.proximity_in $in * a; surface c; buffer blue 24 24 ff0000ff; c.attach blue 0 0; c.damage 0 0 24 24; c.commit; '
     '$tool.set_cursor 1 c 0 0; settle; color a 640 360 24 24 ff0000; $tool.set_cursor $in c 0 0; color a 640 360 24 24 0000ff; $tool.set_cursor $in null 0 0; '
     'color a 640 360 24 24 808080; fake pen out .25 .5; expect $tool.proximity_out; $tool.set_cursor $in c 0 0; settle; color a 640 360 24 24 808080; '
     'ipc config cursor.theme default'),
    ('zwp_tablet: the strip of a pad, whose window goes', PEN + 'expect ts.pad_added $pad; expect $pad.group $group; expect $group.strip $strip; fake pad attach; '
     'expect $pad.enter * * a; fake pad strip; expect $strip.source 1; expect $strip.position 16383; expect $strip.frame *; a.top.destroy; a.xdg.destroy; a.destroy; '
     'drop; fake pad strip; none $strip.*; window b 1280 720; to b 640 360; fake pen out .25 .5; fake pen in .25 .5; expect $pad.enter * * b; fake pad strip; '
     'expect $strip.position 16383; fake pen out .25 .5; ipc config cursor.theme default'),
]


PARKED = [
    ('a bar that opens while there is no monitor belongs to the first one that comes', 'monitors SIGHUP 1; monitors SIGHUP 0; surface bar; '
     'bind layers zwlr_layer_shell_v1; layers.get_layer_surface bar.xdg bar null 2 bar; bar.xdg.set_size 0 40; bar.xdg.set_anchor 13; '
     'bar.xdg.set_exclusive_zone 40; bar.commit; monitors SIGUSR2 1; expect bar.xdg.configure; buffer c 1280 40; bar.attach c 0 0; '
     'bar.commit; box a 0 40 1280 680; monitors SIGUSR2 2; ipc monitor HEADLESS-2 -f; bar.xdg.set_margin 1 0 0 0; bar.commit; '
     'box a 0 41 1280 679; ipc monitor HEADLESS-1 -f'),
    ('nothing gives the focus to a window whose monitor is gone', f'{TOPLEVEL}; '
     f'bind x xdg_activation_v1; {PRESS}; ' + TOKEN.format('k') + '; '
     'node a -m HEADLESS-2; window b; node b -m HEADLESS-1; node b -f; monitors SIGHUP 1; '
     'x.activate $token a; is b focused True; $t.activate s; is b focused True; refused node a -f; is b focused True; '
     'window c; is c focused True; is c visible True; monitors SIGHUP 0; is c focused False; window d; '
     'is d focused False; monitors SIGUSR2 1; is d focused True; is d visible True; is c visible True; monitors SIGUSR2 2'),
    # HEADLESS-1 is smaller then, so the other monitor comes back at another place
    ('a waiting window takes another size: it comes back to the same place on its monitor', 'node a -w side; '
     'node a -t floating; box a 1600 144 640 432; monitors SIGHUP 1; buffer n 400 300; a.attach n 0 0; a.damage 0 0 400 300; '
     'a.commit; box a 1720 210 400 300; ipc monitor HEADLESS-1 --scale 2; monitors SIGUSR2 2; box a 1080 210 400 300; '
     'ipc monitor HEADLESS-1 --scale 1; box a 1720 210 400 300'),
    ('a waiting window floats, and goes to a monitor that is here', 'node a -w side; monitors SIGHUP 1; '
     'node a -t floating; node a -w home; box a 320 144 640 432; monitors SIGUSR2 2'),
]


class Table(Stage):
    def color(self, name, x, y, width, height, want):
        """A part of the first monitor, counted from the corner of a window."""
        area = self.in_buffer('HEADLESS-1', *self.at(name, int(x), int(y)), int(width), int(height))
        self.until(lambda: self.look('HEADLESS-1', *area) == want, lambda: f'{want} in {name}, not {self.look("HEADLESS-1", *area)}: {self.windows()[name]}')

    def around(self, name, color):
        """The shadow that a client draws around its window is cut off."""
        box = self.windows()[name]['box']
        for at in ((-9, 20), (box['width'] + 1, 20), (20, -9), (20, box['height'] + 1)):
            assert self.look('HEADLESS-1', *self.at(name, *at), 8, 8) != color, f'the shadow of {name} at {at}'

    def size(self, name, *want):
        """Soon: a commit can wait for that of another window."""
        self.until(lambda: [self.windows()[name]['box'][key] for key in ('width', 'height')] == [*map(int, want)],
                   lambda: f'{name} has {self.windows()[name]["box"]}')

    def underscan(self, *sizes):
        for edge, size in zip(('left', 'top', 'right', 'bottom'), sizes):
            self.ipc('config', '-m', 'HEADLESS-1', f'underscan.{edge}', size)

    def refused(self, word, name, *args):
        try:
            self.node(name, *args) if word == 'node' else self.ipc(word, name, *args)
        except Failed:
            return
        raise AssertionError(f'{word} {name} {args} is not refused')

    def soon(self, wire, *keys):
        self.target = time.monotonic_ns() + 120_000_000
        seconds, nano = divmod(self.target, 1_000_000_000)
        wire.kept |= dict(zip(keys, (seconds >> 32, seconds & 0xffffffff, nano)))

    def passed(self):
        assert time.monotonic_ns() >= self.target, 'a commit is shown before its time'

    def apart(self, wire, first, second, least):
        """Two frames of a monitor of 60 Hz."""
        gap = int(wire.kept[second]) - int(wire.kept[first])
        assert gap >= int(least), f'{gap} ms between two contents'

    def sandbox(self, wire, *hidden):
        """A client in a security context sees all but these globals, and cannot bind one that it does not see."""
        path = self.path/'sandbox'
        with socket.socket(socket.AF_UNIX) as listener:
            listener.bind(str(path))
            listener.listen()
            wire.pipe('end', 'keep')
            wire('bind', 'm', 'wp_security_context_manager_v1')
            wire('m.create_listener', 'x', str(os.dup(listener.fileno())), '$end')
        for step in ('set_sandbox_engine org.flatpak', 'set_app_id a', 'set_instance_id 1', 'commit'):
            wire(*f'x.{step}'.split(' '))
        inside = Wire(self, path)
        got = sorted(wire.globals.keys() - inside.globals.keys())
        assert got == sorted(hidden), f'hidden: {got}, not {sorted(hidden)}'
        assert not (new := wire.globals.keys() - {*hidden, *HARMLESS}), f'{new}: a sandbox sees it, and may it?'
        inside.globals = wire.globals
        inside('bind', 'd', 'ext_data_control_manager_v1')
        inside('error', 'wl_registry', '0')
        os.close(int(wire.kept['$keep']))

    def drawn(self, *most):
        """At most so many frames since the last time."""
        self.still()
        frames = sum(monitor['frames_rendered'] for monitor in self.query('--perf')['monitors'].values())
        assert not most or frames - self.frames <= int(*most), f'{frames - self.frames} frames'
        self.frames = frames

    def reload(self, settings=''):
        """The file with these settings more, or as it was."""
        file = self.path/'config/shale/init.lua'
        before, _, _ = file.read_text().partition('--more')
        file.write_text(before + ('--more\n' if settings else '') + ''.join(
            'config("{}", "{}")\n'.format(*setting.split('=')) for setting in settings.split(',') if setting))
        self.signal(signal.SIGUSR1)

    def unrule(self):
        """The last rule goes."""
        self.ipc('rule', '-r', self.ipc('rule', '-l').splitlines()[-1].split(':')[0])

    def orphan(self, name):
        """A window whose client got its connection from a process that has ended."""
        connect = socket.socket.connect

        def by_another(*args):
            if (child := os.fork()) == 0:
                connect(*args)
                os._exit(0)
            os.waitpid(child, 0)
        socket.socket.connect = by_another
        try:
            Wire(self)('window', name)
        finally:
            socket.socket.connect = connect

    def ran(self):
        """The command of the binding."""
        self.wait(lambda: self.bound, 'the command of the binding')
        self.bound.clear()

    def middle(self, wire, name, *keys):
        """The middle of a window, for a request."""
        box = self.windows()[name]['box']
        wire.kept |= dict(zip(keys, (box['x'] + box['width'] // 2, box['y'] + box['height'] // 2)))

    def configure(self, wire, name, scale, serial='$serial'):
        """A configuration with this scale on the first monitor that the client knows, which is the right one."""
        wire('m.create_configuration', name, serial)
        for i, head in enumerate(('$h', '$i')):
            wire(f'{name}.enable_head', f'{name}.{i}', head)
            wire(f'{name}.{i}.set_custom_mode', '1280', '720', '0')
            wire(f'{name}.{i}.set_position', str((1 - i) * 1280), '0')
            wire(f'{name}.{i}.set_transform', '0')
        wire(f'{name}.0.set_scale', scale)

    def keep(self, name):
        window = self.windows()[name]
        self.kept = window | {'monitor': window['monitor']['id']}  # the stack of the monitor can differ

    def back(self, name):
        kept = self.kept
        self.keep(name)
        assert self.kept == kept, f'{self.kept}, not {kept}'

    def moved(self, name):
        assert self.windows()[name]['box'] != self.kept['box'], self.kept

    def on(self, name, output):
        """The window is on the monitor of this wl_output of the client."""
        monitor = [e.split(' ')[1] for e in self.outputs if e.startswith(f'{output}.name ')][-1]
        box, = [m['box'] for m in self.state().monitors.values() if m['connector'] == monitor]
        assert self.windows()[name]['box'] == box, f'{self.windows()[name]}, not on {monitor}: {box}'


def main():
    with Table('for _, name in ipairs{"home", "other", "spare"} do workspace(name, {"HEADLESS-1"}) end\n'
               'workspace("side", {"HEADLESS-2"}) workspace("new", {"any"})\n'
               'rule("float", {state = "floating"})\nrule("full", {state = "fullscreen"})\nrule("hidden", {minimized = true})\nanimation("slow", {open = {duration_ms = 600000, '
               'tracks = {"scale"}, scale_from = 0.5, curve = "linear"}, geometry = {duration_ms = 600000, tracks = {"scale"}}})\n'
               'local function fade(from) return {duration_ms = 6000000, tracks = {"opacity"}, opacity_from = from, curve = "linear"} end\n'
               'animation("fades", {open = fade(0.3), show = fade(0.3), hide = fade(1), close = fade(1)})\n') as stage:
        write_cursor_theme(stage.path/'data/icons/squares/cursors', (24, 48))
        stage.named['hand'] = stage.hand
        failed = []
        for what, steps in ROWS + MISUSES + WINDOWS + (ANIMATIONS if FAKES else []) + PARKED:
            if len(sys.argv) > 1 and not any(word in what for word in sys.argv[1:]):
                continue
            wire = Wire(stage)
            step = 'the window'
            try:
                wire('window', 'a')
                assert all(len(offers) == 1 or name in ('wl_output', 'wl_seat') for name, offers in wire.globals.items()), \
                    wire.globals
                for step in steps.split('; '):
                    word = step.split(' ')[0]
                    stage.outputs = getattr(stage, 'outputs', []) + wire.events
                    if '.' in word or hasattr(Wire, word) or word in ('error', 'read'):
                        wire(*step.split(' '))
                    elif word in ('middle', 'configure', 'soon', 'apart', 'sandbox'):
                        getattr(stage, word)(wire, *step.split(' ')[1:])
                    else:
                        assert not wire.error, wire.error
                        stage.do('is_' + step[2:] if word == 'is' else step)
                if wire.socket.fileno() >= 0:  # else the row ended with its error
                    wire.end()
            except (AssertionError, KeyError, ValueError, Failed) as error:
                failed.append(what)
                print(f'RED {what}: {step}: {type(error).__name__} {error}'[:900], file=sys.stderr)
            stage.outputs = []
            stage.ipc('subspace', '-f', 'home')
            wire.close()
            stage.wait(lambda: not stage.windows(), f'{what}: the windows of a dead client to go')
        assert not failed, f'{len(failed)} rows are red'


main()
