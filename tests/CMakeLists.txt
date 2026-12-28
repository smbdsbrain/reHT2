function(reht2_test name)
    add_executable(test_${name} ${name}.cpp)
    target_link_libraries(test_${name} PRIVATE ${ARGN})
    add_test(NAME ${name} COMMAND test_${name})
endfunction()

if(REHT2_ENHANCED)
    add_executable(test_mobile_controls mobile_controls.cpp gamepad_rumble.cpp
        "${PROJECT_SOURCE_DIR}/engine/src/io/GamepadRumble.cpp")
    target_include_directories(test_mobile_controls PRIVATE "${PROJECT_SOURCE_DIR}/engine/src")
    add_test(NAME enhanced.mobile_controls COMMAND test_mobile_controls)
    add_test(NAME enhanced.binary COMMAND reht2 --help)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND
       AND (NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR))
        add_test(NAME enhanced.android_tools COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/android_tools.py")
        add_test(NAME enhanced.artwork COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/harbor_assets.py")
        add_test(NAME enhanced.selection COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/enhanced.py" "$<TARGET_FILE:reht2>"
            --emulator ${CMAKE_CROSSCOMPILING_EMULATOR})
        if(TARGET reht2_launcher AND NOT CMAKE_CROSSCOMPILING)
            add_test(NAME enhanced.launcher COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/launcher.py" "$<TARGET_FILE:reht2_launcher>")
        endif()
    endif()
    return()
endif()

reht2_test(reader reht2_base)
reht2_test(memory reht2_memory)
reht2_test(session reht2_session reht2_memory)
reht2_test(tech reht2_formats)
reht2_test(way reht2_formats)
reht2_test(catalog reht2_assets reht2_memory)
reht2_test(sets reht2_sets)
reht2_test(gamepad reht2_session reht2_presentation)
if(EXISTS "${PROJECT_SOURCE_DIR}/sets/archive/harbor/set.json")
    add_test(NAME sets.provider COMMAND test_sets "${PROJECT_SOURCE_DIR}/sets/archive")
    add_test(NAME sets.delivery COMMAND reht2_trip --sets "${PROJECT_SOURCE_DIR}/sets/archive" --set harbor --headless)
    set_tests_properties(sets.delivery PROPERTIES PASS_REGULAR_EXPRESSION "phase\":\"paid")
    find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND AND (NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR))
        add_test(NAME sets.trip COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/sets_trip.py"
            "$<TARGET_FILE:reht2_trip>" "${PROJECT_SOURCE_DIR}/sets/archive" --runner ${CMAKE_CROSSCOMPILING_EMULATOR})
        set_tests_properties(sets.trip PROPERTIES TIMEOUT 150)
        if(REHT2_GLES2 AND NOT CMAKE_CROSSCOMPILING)
            add_test(NAME sets.render COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/sets_render.py"
                "$<TARGET_FILE:reht2_trip>" "${PROJECT_SOURCE_DIR}/sets/archive")
            set_tests_properties(sets.render PROPERTIES TIMEOUT 250 LABELS graphics)
        endif()
    endif()
endif()
reht2_test(scene reht2_assets reht2_memory)
reht2_test(presentation reht2_presentation reht2_assets)
reht2_test(sound reht2_presentation reht2_formats)
# Generate the batch index and emulator arguments from the same CTest setup.
set(quick_index "")
add_executable(test_warehouse warehouse.cpp)
target_link_libraries(test_warehouse PRIVATE reht2_assets reht2_memory)
foreach(scenario IN ITEMS transform scaled other unbound wrong_side duplicate truncated oblique)
    add_test(NAME warehouse.${scenario} COMMAND test_warehouse "${scenario}")
    string(APPEND quick_index "warehouse\t$<TARGET_FILE:test_warehouse>\t${scenario}\n")
    set_tests_properties(warehouse.${scenario} PROPERTIES LABELS "atomic;wave0;batch_warehouse" TIMEOUT 5)
endforeach()
add_executable(test_steering steering.cpp)
target_link_libraries(test_steering PRIVATE reht2_session reht2_sim reht2_assets reht2_directory)
foreach(scenario IN ITEMS straight parked mirror reverse centre counter speed_lock wrap invalid
        path.projection path.grade path.parallel path.empty
        dock.edge dock.side dock.elevation dock.rotate dock.sweep dock.missing dock.other
        dock.remote dock.miss dock.automatic
        pedal.creep pedal.coast pedal.mass pedal.control pedal.reset
        player.keys player.bounds player.bad_key player.order player.manual)
    add_test(NAME steering.${scenario} COMMAND test_steering "${scenario}")
    string(APPEND quick_index "steering\t$<TARGET_FILE:test_steering>\t${scenario}\n")
    set_tests_properties(steering.${scenario} PROPERTIES LABELS "atomic;wave0;batch_steering" TIMEOUT 5)
endforeach()
add_executable(test_freight freight.cpp)
target_link_libraries(test_freight PRIVATE reht2_session reht2_sim reht2_assets reht2_memory)
foreach(scenario IN ITEMS data.rows data.cuts data.errors data.tech
        pack.volume pack.mass pack.remaining pack.types pack.invalid pack.rate pack.rival
        road.weights road.direction road.reverse road.bypass road.no_entry road.seam
        road.ambiguous road.gap road.missing road.legacy
        sheet.volume sheet.mass sheet.tie sheet.max sheet.same sheet.length
        sheet.units1 sheet.units4 sheet.units9 sheet.distance sheet.price sheet.minimum
        sheet.nominal sheet.bonus sheet.behind sheet.last sheet.overtake sheet.locked
        sheet.ontime sheet.timeout sheet.claim sheet.no_damage sheet.fragile sheet.missing
        sheet.negative sheet.preview sheet.terms sheet.mask sheet.item_length sheet.damage
        sheet.first sheet.paid sheet.lost sheet.late
        load threshold damage loss destroyed deadline drop first place signed)
    add_test(NAME freight.${scenario} COMMAND test_freight "${scenario}")
    string(APPEND quick_index "freight\t$<TARGET_FILE:test_freight>\t${scenario}\n")
    set_tests_properties(freight.${scenario} PROPERTIES LABELS "atomic;wave0;freight;batch_freight" TIMEOUT 5)
endforeach()
add_executable(test_race race.cpp)
target_link_libraries(test_race PRIVATE reht2_session reht2_sim)
foreach(scenario IN ITEMS wall.head wall.sweep wall.slide wall.corner wall.escape wall.end wall.miss
        wall.bridge wall.back wall.turn wall.invalid pair.rear pair.mass pair.opposite pair.clear pair.car
        pair.project pair.separate pair.energy
        world.rival world.traffic world.sandwich fragile settle
        pass.free pass.reverse pass.narrow pass.merge pass.traffic pass.equal pass.player
        convoy.pair convoy.reverse convoy.three convoy.divider convoy.short convoy.rear
        convoy.traffic convoy.equal convoy.player
        follow.free follow.reverse follow.equal follow.short follow.player follow.traffic
        alongside.gain alongside.pace alongside.clear alongside.lateral
        licence.order licence.expiry licence.term
        award.solo award.future award.player award.cancel award.rival award.retire
        dispatch.pace dispatch.reserve dispatch.distant dispatch.ahead
        dispatch.pool dispatch.manual dispatch.clock dispatch.radius dispatch.paid dispatch.occupied
        reject wall touch pending mass finish divider blocked late cancel queue)
    add_test(NAME race.${scenario} COMMAND test_race "${scenario}")
    string(APPEND quick_index "race\t$<TARGET_FILE:test_race>\t${scenario}\n")
    set_tests_properties(race.${scenario} PROPERTIES LABELS "atomic;wave0;race;batch_race" TIMEOUT 5)
endforeach()
foreach(scenario IN ITEMS price round driver refuse yield pace both arrive cancel close
        range change end short exact others settle forfeit last)
    add_test(NAME race.cb.${scenario} COMMAND test_race "cb.${scenario}")
    string(APPEND quick_index "race\t$<TARGET_FILE:test_race>\tcb.${scenario}\n")
    set_tests_properties(race.cb.${scenario} PROPERTIES LABELS "atomic;wave0;race;radio;batch_race" TIMEOUT 5)
endforeach()
add_executable(test_stations stations.cpp)
target_link_libraries(test_stations PRIVATE reht2_session reht2_sim reht2_formats)
foreach(scenario
    outside enter exit rotated boundary opposite height moving reverse stopped moving_arcade
    rate_north rate_south rate_step rate_below
    auto_full auto_5 auto_over auto_zero auto_one auto_partial auto_fraction auto_exact auto_once auto_return
    slider_low slider_high slider_empty slider_half full floor money_exact money_less money_far
    pumping finish cancel interrupt leave restart adjacent double_pay repeat_wait wrong_menu
    clean tiny threshold all_repairs repair_toggle repair_cancel repair_short repair_exact repair_left
    auto_clean auto_threshold auto_wear auto_partial_wear auto_broke
    options_none options_all options_cancel options_short option_toggle option_refund option_replace
    tank_on tank_off tank_burn oil combined forced power_drive engine_brake neutral vents pads highway offroad
    legacy flags unknown tyres_bad damage_bad invalid_stock duplicate_stock version_stock truncated_table keys invalid_key
    trip_arcade trip_pump trip_cancel trip_shop trip_gps trip_save trip_corrupt
    job_0 job_1 job_2 job_3 job_4 job_5 job_6
    buy_0 buy_1 buy_2 buy_3 buy_4 buy_5 buy_6 buy_7 buy_8 buy_9 buy_10 buy_11 buy_12 buy_13 buy_14 buy_15 buy_16 buy_17 buy_18)
    add_test(NAME stations.${scenario} COMMAND test_stations "${scenario}")
    string(APPEND quick_index "stations\t$<TARGET_FILE:test_stations>\t${scenario}\n")
    set_tests_properties(stations.${scenario} PROPERTIES LABELS "atomic;wave0;stations" TIMEOUT 5)
endforeach()
add_custom_target(quick_stations_data DEPENDS test_stations reht2_delivery)

add_executable(test_devices devices.cpp)
target_link_libraries(test_devices PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario
    frame_below frame_above frame_clear glass_plain glass_stop glass_hot glass_zero glass_invalid
    hit_small hit_threshold hit_rear hit_angle hit_side hit_first hit_second hit_third hit_cap hit_stale hit_bad
    torque_plain torque_boost torque_zero torque_bad
    fire_start fire_repeat fire_near fire_break fire_far fire_hold fire_delayed fire_suppressed fire_free fire_empty
    fire_60 fire_burnt fire_cooling fire_restart fire_fuel fire_engine fire_invalid fire_charge1 fire_charge2 fire_charge3 fire_charge4 fire_fifth
    service_engine service_cab service_cancel service_short service_swap service_hold service_911 service_empty
    hud_full hud_half hud_low hud_cost hud_warning hud_healthy hud_road hud_dirt
    horn_light horn_heavy horn_bonus horn_mute horn_off horn_cabin
    radar_none radar_near radar_half radar_max radar_direction radar_paint radar_before radar_after radar_meter radar_ticket
    patrol_plain patrol_paint patrol_close patrol_far patrol_bad patrol_remove patrol_red
    risk_low risk_equal risk_high risk_miss risk_wrap risk_fuel risk_legal risk_body risk_car risk_empty risk_terms risk_raw risk_mask risk_scanner risk_odd risk_even
    trip_device trip_horn trip_scanner trip_hidden trip_camera trip_paint trip_fire trip_four trip_water trip_dry trip_snorkel trip_frame trip_wrong trip_level
    save_still save_fire save_cool save_charge save_engine save_clock save_kind save_drop save_high save_bad_charge
    gps_off gps_ahead gps_left gps_right gps_offer gps_cancel gps_unreachable
    hold_horn hold_release hold_cancel hold_repress hit_exact)
    add_test(NAME devices.${scenario} COMMAND test_devices "${scenario}")
    string(APPEND quick_index "devices\t$<TARGET_FILE:test_devices>\t${scenario}\n")
    set_tests_properties(devices.${scenario} PROPERTIES LABELS "atomic;wave0;devices" TIMEOUT 5)
endforeach()
add_custom_target(quick_devices_data DEPENDS test_devices reht2_delivery)

add_executable(test_wheels wheels.cpp)
target_link_libraries(test_wheels PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
set(wheel_cases
    air_spin air_stop steer_left steer_right steer_fixed engine_lock brake_at_rest idle_drive
    abs angle axle_bump bad_angle bad_axle bad_brake
    bad_count bad_forward bad_ground bad_height bad_lift bad_limit
    bad_mass bad_radius bad_rate bad_speed bad_travel bad_tyre
    bad_wear bad_work bottom brake_floor braking_pitch coast
    compressed corner crash_both crash_frame crash_plain crash_spring
    custom_dry custom_wet custom_work damper dropped extra_rotation
    file_magic file_nan file_negative file_ok file_range file_scene
    file_short file_tail file_tech file_version free_fall front_brake
    gear_four gear_seam gear_steer gear_trailer gear_wet gear_yaw
    half_abs half_thrust half_wet impact_combined impact_floor impact_frame
    impact_peak inside install_abs lock lock_threshold long_nose
    partial_abs payload pit rear_drive rebound rest_length
    reverse_pitch reverse_spin settle speed_wear spin static_four
    static_six static_trailer step_rate still stop_empty stop_loaded
    tandem tile_bad tile_edge tile_empty tile_flat tile_height
    tile_huge tile_layers tile_nan tile_negative tile_reverse tile_slope
    tile_twice traction tyre_switch ventilation worn_dirt worn_road
    worn_standard zero_friction)
foreach(row RANGE 0 5)
    foreach(kind 00 01 02 03 04 05 06 07 08 09 10 11 12 13)
        list(APPEND wheel_cases "grip_${row}_${kind}")
    endforeach()
endforeach()
foreach(scenario IN LISTS wheel_cases)
    add_test(NAME wheels.${scenario} COMMAND test_wheels "${scenario}")
    string(APPEND quick_index "wheels\t$<TARGET_FILE:test_wheels>\t${scenario}\n")
    set_tests_properties(wheels.${scenario} PROPERTIES LABELS "atomic;wave0;wheels" TIMEOUT 5)
endforeach()
add_custom_target(quick_wheels_data DEPENDS test_wheels reht2_delivery)

add_executable(test_depots depots.cpp)
target_link_libraries(test_depots PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario
    stock_read stock_truncate stock_magic stock_version stock_count stock_bound stock_per_town
    stock_duplicate stock_item stock_tail stock_size empty_catalogue bad_id bad_name
    bad_body pre_disguised bad_progress used_twice fuel_in_town illegal_in_town bad_index
    empty_board single_column address indexed bad_gate no_body no_self
    group oil lifetimes seed item_weight destination_weight list_local
    list_remote list_invalid list_stable list_renew list_no_rng reverse_clock huge_clock
    clock_step clock_repeat left before_due at_due before_turn turn
    after_turn exact_deadline quiet quiet_exact quiet_rejected quiet_full quiet_unload
    wrong_column wrong_ticket gate_missing trailer tanker unreachable town_gap
    leg_out rate allowance car capacity progress_edge risk
    scanner declaration box height sphere bad_pose nearest
    physical_gate outside info remote orphan keep_visible duplicate
    mass_full volume_full second_lot reverse_load different_truck fixed_terms wrong_receiver
    partial_drop reverse_drop joint_drop drop_once
    driveway bad_driveway wrong_floor yard_price yard_repeat)
    add_test(NAME depots.${scenario} COMMAND test_depots "${scenario}")
    string(APPEND quick_index "depots\t$<TARGET_FILE:test_depots>\t${scenario}\n")
    set_tests_properties(depots.${scenario} PROPERTIES LABELS "atomic;wave0;depots" TIMEOUT 5)
endforeach()
add_custom_target(quick_depots_data DEPENDS test_depots reht2_delivery)

add_executable(test_manifest manifest.cpp)
target_link_libraries(test_manifest PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
    initial wrong_start wrong_vehicle changed_price changed_time late_activation
    wrong_height receiver_pickup absent_bay duplicate stale overweight
    disconnected second_ticket only_two old_damage joint joint_round
    joint_damage joint_late both_limits unshrunk own_distances clock_shift
    world_origin monotone repost deadline_equal expire_one expire_two
    shorter_second late_after_hit late_then_paid tiny_impact different_resistance compound
    lost_one lost_near_zero lost_final estimate estimate_damage all_forfeit
    forfeit_twice forfeit_damage crossing vertical_miss loading_only first_early
    no_double mixed_finish partial_hit partial_cancel partial_expire play_joint
    play_solo play_prestart play_duplicate play_speed play_clock play_mass
    play_overload play_drop play_impact play_destroy play_partial play_partial_drop
    play_rank_change play_expire play_paid_once save_empty save_legacy save_command
    save_partial save_turn save_pair save_rle save_tick_mismatch save_wrong_world
    save_wrong_table save_wrong_race save_changed_state save_finished save_truncated save_extended
    save_checksum save_version save_frequency save_size save_total save_overflow
    save_no_first save_poison_turn save_cancel save_zero save_split
    missing_destination secondary_unreachable copy_lifetime deadline_skip deadline_tie)
    add_test(NAME manifest.${scenario} COMMAND test_manifest "${scenario}")
    string(APPEND quick_index "manifest\t$<TARGET_FILE:test_manifest>\t${scenario}\n")
    set_tests_properties(manifest.${scenario} PROPERTIES LABELS "atomic;wave0;manifest" TIMEOUT 5)
endforeach()
add_custom_target(quick_manifest_data DEPENDS test_manifest reht2_delivery)

add_executable(test_competition competition.cpp)
target_link_libraries(test_competition PRIVATE reht2_session reht2_sim reht2_assets reht2_directory)
foreach(scenario IN ITEMS
        sales.unknown sales.withdraw sales.hire sales.reserved sales.used
        sales.stolen sales.hidden sales.duplicate sales.police sales.mafia
        sales.role sales.tractor sales.rear sales.car sales.empty
        sales.heavy sales.smaller sales.same sales.badid sales.price
        sales.absent sales.occupied sales.staff sales.boss sales.mismatch
        sales.debt sales.poor sales.retained sales.exact sales.credit
        sales.overflow sales.counter sales.swap_order sales.no_double sales.priority
        sales.own_tractor sales.value sales.best sales.smaller_wallet sales.skill
        sales.first sales.stamp sales.paid sales.removed sales.untouched
        sales.others sales.link sales.share sales.restock recruitment.unknown
        recruitment.self recruitment.no_right recruitment.employed recruitment.human recruitment.cargo
        recruitment.reserved recruitment.late recruitment.due recruitment.logo recruitment.reserve_logo
        recruitment.exact recruitment.poverty recruitment.enough recruitment.overflow recruitment.notice
        recruitment.prior recruitment.earlier recruitment.advance recruitment.cash recruitment.count
        recruitment.same recruitment.other recruitment.leader recruitment.subcontract recruitment.twice
        recruitment.share recruitment.rehire recruitment.payroll recruitment.old_firm recruitment.beneficiary
        showroom.inactive showroom.away showroom.disabled showroom.mode showroom.boundary
        showroom.automatic showroom.split showroom.again showroom.player_first showroom.ai_first
        showroom.once showroom.at showroom.cost showroom.candidate showroom.total
        showroom.history showroom.stand showroom.refill showroom.stable showroom.identity
        showroom.job showroom.resume files.version files.old files.short
        files.checksum files.catalogue files.repeat files.flags files.nested
        files.unpopulated files.future files.champion files.no_sales files.wrong_driver
        files.site files.source files.destination files.same files.empty
        files.many files.amount files.worker files.account files.employer
        files.fired files.departure files.return files.fee files.count
        files.missing files.owner files.outside files.model files.excess
        career.start career.single career.empty career.rank career.preview
        career.variant career.duration career.expense career.read_only career.repeat
        career.expired career.empty_cash career.exact career.one career.off_map
        career.below career.cost career.logo career.consume career.vehicle
        career.empty_stand career.contract career.threshold career.stamp career.once
        career.marked career.release career.timer career.restore exit_job.decline
        exit_job.unknown exit_job.bound exit_job.tied exit_job.period exit_job.automatic
        exit_job.resume exit_job.retained exit_job.liquid exit_job.who exit_job.when
        exit_job.refund exit_job.standings exit_job.inactive exit_job.saved exit_job.unchanged
        transfer_job.locked transfer_job.deadline transfer_job.employee transfer_job.logo transfer_job.licence
        transfer_job.cost transfer_job.paid transfer_job.no_debit transfer_job.one_job transfer_job.share
        transfer_job.title transfer_job.lock_cab transfer_job.file transfer_job.replay transfer_job.later
        championship.player championship.below championship.final_cost championship.loss championship.ai
        championship.clock championship.once championship.reopen championship.after championship.transfer)
    add_test(NAME competition.${scenario} COMMAND test_competition "${scenario}")
    string(APPEND quick_index "competition\t$<TARGET_FILE:test_competition>\t${scenario}\n")
    set_tests_properties(competition.${scenario} PROPERTIES LABELS "atomic;wave0;competition;batch_competition" TIMEOUT 5)
endforeach()
add_custom_target(quick_competition_data DEPENDS test_competition reht2_trip reht2_delivery)

add_executable(test_onboard onboard.cpp)
target_link_libraries(test_onboard PRIVATE reht2_session reht2_sim reht2_assets reht2_directory reht2_presentation)
foreach(scenario IN ITEMS
        spring.empty spring.kit spring.frame spring.impact spring.cabin
        spring.both spring.invalid spring.negative spring.bad_trim spring.limit
        spring.passive spring.lower_stop spring.unload spring.install spring.airborne
        spring.two_wheels spring.driving spring.rate spring.dip spring.level
        spring.balance spring.compression spring.copy spring.no_floor spring.regulated
        spring.added spring.upper_stop spring.removed spring.rise spring.bleed
        spring.reset spring.bump spring.return spring.damper spring.trough
        spring.kerb spring.rolling automatic.hold automatic.redline automatic.legacy
        automatic.manual automatic.reverse automatic.stop automatic.wrong_way automatic.first
        automatic.launch automatic.single automatic.reverse_shift automatic.coast automatic.gain
        automatic.fast automatic.fast_wait automatic.slow automatic.request automatic.cancel
        automatic.cutoff automatic.clutch automatic.overrun automatic.redirect automatic.manual_same
        automatic.invalid automatic.normal automatic.skip automatic.once automatic.up
        automatic.up_delay driver.ctrl driver.brake driver.turn driver.latched
        driver.engine driver.auto driver.manual driver.rebind driver.first
        driver.up driver.launch driver.pending driver.gear driver.ramp
        driver.boost driver.three_quarters driver.ordinary driver.release driver.persist
        driver.tape driver.restored saddle.pin saddle.weight saddle.motion
        saddle.reserve saddle.empty saddle.release world.before world.automatic
        world.height world.contacts world.probes world.clock world.motion
        world.fuel world.valuation world.dashboard world.reset world.replace
        world.lost world.receipt f3.min f3.max f3.tiny
        f3.zero f3.debt f3.no_units f3.empty f3.paid
        f3.zero_load f3.round f3.invalid f3.saturate f3.unbounded
        f3.active f3.wide f3.long f3.title f3.reverse
        f3.neutral f3.standard f3.damage f3.overflow f3.power
        f3.speed f3.odometer f3.fuel f3.tyres f3.kit
        f3.route f3.tons f3.volume f3.bars f3.age
        f3.price f3.vehicle f3.cash f3.mixed f3.footer
        f3.unchanged f3.panel dial.mph dial.zero dial.three
        dial.truncate dial.kmh dial.ten dial.last
        response.start response.wait response.rpm response.fuel response.contact
        response.start_force response.skip response.cutoff response.restart response.neutral
        response.braking response.reset response.room response.same response.driving
        history.cold_revs history.cold_force history.neutral history.same history.reverse
        history.zero history.shaft history.sign history.idle history.half
        history.fade history.cosine history.window history.steady history.count
        history.wrap history.restore history.burst history.direction history.reengage)
    add_test(NAME onboard.${scenario} COMMAND test_onboard "${scenario}")
    string(APPEND quick_index "onboard\t$<TARGET_FILE:test_onboard>\t${scenario}\n")
    set_tests_properties(onboard.${scenario} PROPERTIES LABELS "atomic;wave0;onboard;batch_onboard" TIMEOUT 5)
endforeach()
add_custom_target(quick_onboard_data DEPENDS test_onboard reht2_trip reht2_delivery)

add_executable(test_crossing crossing.cpp ../apps/trip_diary.cpp)
target_link_libraries(test_crossing PRIVATE reht2_session reht2_sim reht2_presentation)
foreach(scenario IN ITEMS
        via.paid via.towns via.order via.storm via.weather
        via.time via.target via.bend via.place via.rival
        via.receiver via.receipt via.load via.branch via.notice
        via.roads via.panel via.chart via.pin via.contact
        via.loss via.lag via.odometer via.reveal via.edition
        via.tamper normal.paid normal.towns normal.order normal.storm
        normal.weather normal.time normal.target normal.bend normal.place
        normal.rival normal.receiver normal.receipt normal.load normal.branch
        normal.notice normal.roads normal.panel normal.chart normal.pin
        normal.contact normal.loss normal.lag normal.odometer normal.reveal
        normal.edition normal.tamper compare.seed compare.gate compare.clock
        compare.distance compare.tariff compare.due compare.pay compare.route
        compare.ordinary police.rank police.call police.refused police.free
        police.sequence police.pending police.warn police.air police.stop
        police.amount police.account police.once police.signals police.hazard
        police.history police.repeat police.silent police.first police.second
        police.prize police.deadline exact.due exact.phase exact.end
        exact.position exact.rival exact.fine exact.net exact.cargo
        exact.cost exact.once exact.arrival exact.message exact.refusal
        exact.weather exact.again exact.hud late.due late.phase
        late.end late.position late.rival late.fine late.net
        late.cargo late.cost late.once late.arrival late.message
        late.refusal late.weather late.again late.hud cancel.due
        cancel.phase cancel.end cancel.position cancel.rival cancel.fine
        cancel.net cancel.cargo cancel.cost cancel.once cancel.arrival
        cancel.message cancel.refusal cancel.weather cancel.again cancel.hud
        panel.cut_film panel.cut_title panel.cut_role panel.cut_hint panel.cut_amount
        panel.end_film panel.end_title panel.end_role panel.end_hint panel.end_amount
        panel.bad_film panel.bad_title panel.bad_role panel.bad_hint panel.bad_amount
        panel.cut_blocks memory.clear memory.back memory.partial memory.jump
        memory.others memory.wet memory.two memory.leg memory.funds
        memory.lost memory.paid memory.cap memory.retain memory.queue
        memory.reset)
    add_test(NAME crossing.${scenario} COMMAND test_crossing "${scenario}")
    string(APPEND quick_index "crossing\t$<TARGET_FILE:test_crossing>\t${scenario}\n")
    set_tests_properties(crossing.${scenario} PROPERTIES LABELS "atomic;wave0;crossing;batch_crossing" TIMEOUT 5)
endforeach()
add_custom_target(quick_crossing_data DEPENDS test_crossing reht2_trip reht2_delivery)

add_executable(test_tail tail.cpp)
target_link_libraries(test_tail PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
        shape.start shape.span shape.end shape.axle shape.broad shape.pure
        shape.same shape.free shape.height shape.lane shape.behind shape.range
        shape.stop shape.follow shape.reverse shape.empty shape.cross shape.middle
        shape.across shape.tilt shape.turn shape.anchor shape.change shape.wrap
        shape.transfer shape.zero shape.gap shape.invalid shape.dropped shape.restore
        hit.bridge hit.low hit.lane hit.bare hit.no_energy hit.separate
        hit.still hit.bad hit.nan hit.forward hit.flank hit.lateral
        hit.glance hit.front hit.cab hit.tail_tail hit.tail_distance hit.tail_pair
        hit.folded hit.rotated hit.mirror hit.time hit.point hit.normal
        hit.part hit.impulse hit.velocity hit.momentum hit.energy hit.touch
        dry.miss dry.chain dry.chain_cargo dry.chain_firm dry.soft dry.worker
        dry.mass dry.cargo dry.hot dry.clock dry.owner dry.angle
        dry.hud dry.swap dry.follow dry.save dry.touch dry.hinge
        dry.restore dry.keep dry.transfer dry.next dry.retry dry.record
        dry.no_body dry.unknown dry.oversize dry.bad_angle dry.fire_time dry.phantom
        dry.broken dry.short_file dry.empty_file dry.debit dry.pay dry.receipt
        dry.net dry.cost oil.miss oil.chain oil.chain_cargo oil.chain_firm
        oil.soft oil.worker oil.mass oil.cargo oil.hot oil.clock
        oil.owner oil.angle oil.hud oil.swap oil.follow oil.save
        oil.touch oil.hinge oil.restore oil.keep oil.transfer oil.next
        oil.retry oil.record oil.no_body oil.unknown oil.oversize oil.bad_angle
        oil.fire_time oil.phantom oil.broken oil.short_file oil.empty_file oil.debit
        oil.pay oil.receipt oil.net oil.cost barrier.bridge barrier.cab
        barrier.moving_away barrier.drop barrier.swing barrier.tail barrier.time barrier.position
        barrier.normal barrier.mass barrier.stop barrier.clear mixed.car mixed.replace
        mixed.slot mixed.repeat mixed.law mixed.player mixed.both mixed.again
        mixed.second mixed.end mixed.rival mixed.damage mixed.order mixed.strength
        mixed.one race.player race.human race.hud race.traffic race.posted
        race.wall race.stop race.miss race.car race.flow race.queue
        race.grid race.loads race.separate race.brake race.one fire.dry
        fire.edge fire.tip fire.vertical fire.change fire.again fire.clock
        fire.wrap fire.heat fire.kicks fire.local fire.reload fire.ledger
        fire.cold fire.spent rolling.idle rolling.capture rolling.v17 rolling.speed
        rolling.gear rolling.position rolling.steer rolling.clock rolling.bill rolling.old_board
        rolling.collect rolling.exchange rolling.elsewhere rolling.wrong_yaw rolling.ticket rolling.clear
        rolling.balance rolling.resume rolling.direction rolling.continue rolling.repeat box.gentle
        box.overpass box.flame box.joint box.position box.speed box.damage
        box.value box.engine box.cab box.reload box.order box.hud
        box.rest box.once tank.gentle tank.overpass tank.flame tank.joint
        tank.position tank.speed tank.damage tank.value tank.engine tank.cab
        tank.reload tank.order tank.hud tank.rest tank.once
)
    add_test(NAME tail.${scenario} COMMAND test_tail "${scenario}")
    string(APPEND quick_index "tail\t$<TARGET_FILE:test_tail>\t${scenario}\n")
    set_tests_properties(tail.${scenario} PROPERTIES LABELS "atomic;wave0;tail;batch_tail" TIMEOUT 5)
endforeach()
add_custom_target(quick_tail_data DEPENDS test_tail reht2_trip)

add_executable(test_relay relay.cpp)
target_link_libraries(test_relay PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
        control.opening control.zero control.overflow control.same_model control.lorry control.invalid
        control.by_contract control.self control.bad_catalog control.tract control.assigned control.car
        control.driver control.crew control.licence control.free control.equipment control.scheduled
        control.menu control.switch_back control.equal control.idle_load control.ordinary control.release
        control.ex_employee ownership.market ownership.two ownership.circle ownership.bought ownership.no_body
        ownership.twins ownership.bare_ai ownership.twins_disk ownership.twins_back ownership.three ownership.return_bare
        ownership.unowned ownership.same_car ownership.dispose storage.valid storage.length storage.version
        storage.assignment storage.dry storage.fuel storage.seed storage.driver storage.crew_order
        storage.human_order storage.distance storage.split storage.legacy storage.book storage.tail
        storage.checksum storage.prefix storage.nan_angle storage.excess_angle storage.empty storage.past_limit
        storage.extra storage.false_owner storage.nested storage.old_body storage.mask_on_lorry storage.orphan
        oil.ticket oil.deadline oil.tariff oil.value oil.amount oil.cargo
        oil.integrity oil.port oil.target oil.body oil.pose oil.progress
        oil.clock oil.cash oil.wage oil.limit oil.locked oil.drive
        oil.steer oil.missing_rig oil.joint oil.split_turn oil.brake oil.tyres
        oil.together oil.back oil.storage oil.timeout general.ticket general.deadline
        general.tariff general.value general.amount general.cargo general.integrity general.port
        general.target general.body general.pose general.progress general.clock general.cash
        general.wage general.limit general.locked general.drive general.steer general.missing_rig
        general.joint general.split_turn general.brake general.tyres general.together general.back
        general.storage general.timeout pump.due pump.cost pump.quantity pump.zero
        pump.receiver pump.point pump.phantom pump.no_rear pump.wrong_ticket pump.cargo
        pump.weight pump.brakes pump.speed pump.rear_speed pump.time pump.held
        pump.driver pump.current pump.detach pump.deny pump.couple pump.hand_back
        pump.old_due pump.joint pump.away pump.employee pump.drop pump.finish
        pump.clear pump.income pump.once pump.keep pump.clock pump.no_bonus
        pump.driver_free pump.next dock.due dock.cost dock.quantity dock.zero
        dock.receiver dock.point dock.phantom dock.no_rear dock.wrong_ticket dock.cargo
        dock.weight dock.brakes dock.speed dock.rear_speed dock.time dock.held
        dock.driver dock.current dock.detach dock.deny dock.couple dock.hand_back
        dock.old_due dock.joint dock.away dock.employee dock.drop dock.finish
        dock.clear dock.income dock.once dock.keep dock.clock dock.no_bonus
        dock.driver_free dock.next reopen.old_board reopen.no_goods reopen.wrong_spec reopen.wrong_item
        reopen.wrong_rate reopen.no_bill reopen.requires_source reopen.speed reopen.gear reopen.origin
        reopen.steer reopen.hinge reopen.ticket reopen.time reopen.rate reopen.no_grid
        reopen.detach reopen.current reopen.distance reopen.odom reopen.job reopen.position
        reopen.joint reopen.cash reopen.repeat reopen.reclaim payout.no_fleet payout.foreign
        payout.late payout.stale payout.net payout.licence payout.staff payout.clock
        payout.payroll payout.health payout.no_repeat payout.file route.expire route.funds
        route.award route.outlay route.edge route.prepaid route.broke route.renewal
        route.contract route.refund route.close route.retain route.return_share)
    add_test(NAME relay.${scenario} COMMAND test_relay "${scenario}")
    string(APPEND quick_index "relay\t$<TARGET_FILE:test_relay>\t${scenario}\n")
    set_tests_properties(relay.${scenario} PROPERTIES LABELS "atomic;wave0;relay;batch_relay" TIMEOUT 5)
endforeach()
add_custom_target(quick_relay_data DEPENDS test_relay reht2_trip)

add_executable(test_population population.cpp)
target_link_libraries(test_population PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
        paint.base paint.first paint.second paint.third paint.fourth paint.fifth
        paint.static paint.offset paint.space paint.name paint.part paint.range
        paint.excess paint.zero paint.dangling paint.bad paint.double paint.self
        paint.loop paint.suffix paint.negative paint.huge lod.park lod.near
        lod.cut lod.middle lod.far lod.stay lod.leave lod.approach
        lod.enter lod.hold lod.depart lod.reverse lod.return lod.jump
        lod.jitter rig.mass rig.brake rig.volume rig.type rig.source
        rig.tanker rig.bare rig.foreign rig.double rig.pickup rig.rear
        rig.front rig.badbody rig.badtype rig.tankflag rig.dryflag rig.wrongbay
        rig.wrongfuel rig.buyer rig.blocked rig.last rig.blocked_oil rig.load
        rig.fuel rig.station rig.terminal rig.tariff rig.expired rig.tag
        rig.mistarget rig.badgate rig.misload rig.delivery rig.spill rig.split
        market.empty market.duplicate market.invalid market.next market.remove market.ordered
        market.bought market.used market.rare market.open market.balanced market.duration
        market.second market.full market.overflow market.vacate market.protected market.repeat
        opening.market opening.firm opening.badlink opening.tractor opening.missing opening.legacy
        opening.oldwait opening.repeat opening.seed opening.zero opening.count opening.drivers
        opening.waiting opening.stand opening.mass opening.rear opening.solo opening.attached
        opening.ready opening.town opening.seeds opening.duplicate opening.version opening.short
        opening.checksum opening.nested opening.new_seed opening.stable work.paused work.unplanned
        work.retry work.stale work.rotate work.split_rotate work.start work.balance
        work.reserve work.unique work.match work.occupied work.progress work.expense
        work.preserve work.deadline work.arrival work.salary work.again work.split
        work.resume work.failed work.unlicensed
        terminal.far terminal.stale terminal.ticket terminal.quote terminal.rig terminal.buyer
        terminal.closed terminal.load terminal.detach terminal.return terminal.finish terminal.cash)
    add_test(NAME population.${scenario} COMMAND test_population "${scenario}")
    string(APPEND quick_index "population\t$<TARGET_FILE:test_population>\t${scenario}\n")
    set_tests_properties(population.${scenario} PROPERTIES LABELS "atomic;wave0;population;batch_population" TIMEOUT 5)
endforeach()
add_custom_target(quick_population_data DEPENDS test_population reht2_delivery reht2_trip)

add_executable(test_display display.cpp)
target_link_libraries(test_display PRIVATE reht2_session reht2_presentation reht2_sim reht2_assets reht2_directory reht2_formats)
foreach(scenario IN ITEMS
        settings.base settings.lite settings.legacy settings.modes settings.ranges settings.size
        settings.fields settings.restore settings.mismatch settings.short settings.extra settings.corrupt
        settings.mode settings.distance settings.mirrors settings.effects settings.memory settings.tiny
        video.rows video.same video.forward video.candidate video.wrap video.prompt
        video.draft video.enter video.late video.counter video.final video.escape
        video.fail video.expiry video.skip video.no video.yes video.guard
        video.repeat video.lock video.reset video.widescreen
        adjust.both adjust.single adjust.none adjust.range adjust.off adjust.trails
        adjust.shine adjust.high adjust.cycle adjust.rollback adjust.retain adjust.plus
        adjust.minus
        hints.delay hints.move hints.next hints.click hints.key hints.wheel
        hints.leave hints.bar hints.zero hints.gap hints.disabled hints.nav
        hints.scale hints.ru0 hints.ru1 hints.ru2 hints.ru3 hints.ru4
        hints.ru5 hints.ru6 hints.ru7 hints.ru8 hints.en0 hints.en1
        hints.en2 hints.en3 hints.en4 hints.en5 hints.en6 hints.en7
        hints.en8
        glyph.rgb glyph.footer glyph.bad_footer glyph.end glyph.extra glyph.flip
        glyph.truncated glyph.header glyph.empty glyph.origin glyph.width glyph.height
        glyph.huge glyph.bits glyph.encoding glyph.palette glyph.index glyph.base
        glyph.id glyph.tail glyph.ru glyph.latin glyph.shape glyph.guide glyph.lines
        glyph.blank glyph.yo glyph.ascii glyph.unknown glyph.mask
        texture.reject texture.low texture.small texture.minimum texture.medium texture.simple
        texture.none texture.two texture.four texture.sixteen texture.thirty texture.thirtytwo
        texture.ram texture.enough texture.unlimited texture.exact texture.tiny texture.bound
        texture.invalid texture.zero texture.odd texture.scale texture.opacity texture.clear
        texture.palette texture.repeat
        trail.reverse trail.idle trail.off trail.slow trail.air trail.one
        trail.time trail.straight trail.turn trail.short trail.join trail.impact
        trail.back trail.gravity trail.expiry trail.paused trail.shelter trail.dry
        trail.wet trail.spray trail.all trail.height trail.forward trail.repeat
        trail.full trail.teleport trail.rewind trail.pause_live trail.rubber trail.wind
        render.slope render.none render.middle render.exclude render.off render.pool
        render.dust render.materials render.names render.chrome render.under render.rotate
        render.hidden render.fog render.tiny render.outside render.overlay render.range
        render.reflect render.invert render.skip render.cockpit render.hud render.night
        render.ports render.side render.behind render.flip render.driver render.steer
        render.shader
        grid.near grid.far grid.count grid.full grid.coarse grid.edge
        grid.adjacent grid.winding grid.corner grid.budget grid.collision
        grid.shore grid.bonnet grid.flat grid.neighbour)
    add_test(NAME display.${scenario} COMMAND test_display "${scenario}")
    string(APPEND quick_index "display\t$<TARGET_FILE:test_display>\t${scenario}\n")
    set_tests_properties(display.${scenario} PROPERTIES LABELS "atomic;wave0;display;batch_display" TIMEOUT 5)
endforeach()
add_custom_target(quick_display_data DEPENDS test_display reht2_delivery reht2_trip)

add_executable(test_sport sport.cpp)
target_link_libraries(test_sport PRIVATE reht2_session reht2_presentation reht2_sim)
foreach(scenario IN ITEMS
        lobby.host lobby.alone lobby.bad_host lobby.mode lobby.stale lobby.course
        lobby.direction lobby.traffic lobby.level lobby.weather lobby.bad_ip lobby.version
        lobby.trailer lobby.slot lobby.paint lobby.palette lobby.duplicate lobby.ascii
        lobby.empty lobby.space lobby.utf lobby.length lobby.punctuation lobby.capacity
        lobby.ninth lobby.reuse lobby.host_exit lobby.leave lobby.guest lobby.early
        lobby.late lobby.reload lobby.waiting lobby.drop lobby.repeat lobby.cancel
        lobby.barrier lobby.input drive.tick drive.lights drive.old drive.round
        drive.stranger drive.manual drive.power drive.turn drive.close drive.podium
        drive.rematch drive.start drive.reverse drive.left drive.right drive.timeout
        drive.gas drive.brake drive.reset drive.isolate lap.start lap.height
        lap.left lap.right lap.reverse lap.skip lap.twice lap.shortcut
        lap.withdraw lap.first lap.second lap.third lap.after trial.behind
        trial.past trial.edge trial.park trial.check trial.skip trial.before
        trial.repeat trial.detour trial.area trial.stationary trial.middle trial.line
        trial.exit ball.south ball.east ball.north ball.west ball.guest
        ball.no_touch ball.quit ball.invalid ball.paused ball.block ball.wait
        ball.restart ball.below ball.limit ball.over ball.sealed ball.post
        ball.corner ball.drag ball.rest ball.speed ball.none ball.door
        ball.two ball.tail ball.away ball.mass ball.centre ball.last
        ball.cap table.empty table.threshold table.time table.laps table.gates
        table.road table.sort table.penalty table.tie table.quit table.one
        table.two table.points table.equal wire.hello wire.tag wire.version
        wire.cut wire.bits wire.extra wire.name wire.role wire.large
        wire.ghost wire.null wire.drive wire.pedal wire.key wire.zero
        wire.leave wire.ack wire.size wire.race wire.settings wire.back
        wire.refused wire.corrupt wire.missing wire.repeat wire.aliases wire.invalid
        wire.nan wire.winner wire.owner wire.future wire.roster wire.clip
        wire.same wire.late wire.nonce wire.dataset wire.swap wire.rewind
        wire.phase wire.lost wire.next wire.close keys.left keys.right
        keys.both keys.gas keys.back keys.conflict keys.change keys.hand
        keys.analogue keys.delay keys.kick keys.stop
        map.front map.left map.behind map.wrap map.line map.clamp
        map.trial map.nearby map.hidden map.owner map.empty map.wrong
        map.waiting map.drive map.result map.switch)
    add_test(NAME sport.${scenario} COMMAND test_sport "${scenario}")
    string(APPEND quick_index "sport\t$<TARGET_FILE:test_sport>\t${scenario}\n")
    set_tests_properties(sport.${scenario} PROPERTIES LABELS "atomic;wave0;sport;batch_sport" TIMEOUT 5)
endforeach()
add_custom_target(quick_sport_data DEPENDS test_sport reht2_delivery reht2_sport)

add_executable(test_video video.cpp)
target_link_libraries(test_video PRIVATE reht2_session reht2_presentation)
foreach(scenario IN ITEMS
        clock.start clock.empty clock.still clock.short clock.carry clock.frame
        clock.clamp clock.jump clock.long clock.max clock.focus clock.recover
        clock.micro clock.normal clock.stop clock.step clock.home clock.faster
        clock.slower clock.fraction clock.end clock.exit clock.back clock.rewind
        clock.pivot clock.backstep clock.negative clock.negative_slow codec.tail codec.bounds
        codec.seek codec.reverse codec.packed codec.copy codec.actor codec.air
        codec.spawn codec.despawn codec.camera codec.money codec.hud codec.bill
        codec.remove codec.sky codec.rain codec.impact codec.dent codec.turn
        codec.clock codec.engine codec.handbrake codec.room codec.voice codec.shot
        codec.horn file.seal file.empty file.zero file.short file.dataset
        file.edition file.truncate file.corrupt file.magic file.version file.count
        file.extra file.shorter file.long file.packed file.slots file.tick
        file.missing invalid.duplicate invalid.gap invalid.partial invalid.start invalid.nan
        invalid.inf invalid.room invalid.label invalid.path invalid.world invalid.contact
        invalid.gear invalid.slot invalid.dent invalid.speed invalid.zoom invalid.panel
        invalid.deadline invalid.place invalid.wallet invalid.sound invalid.gain invalid.pan
        invalid.actor invalid.air invalid.object invalid.lamps invalid.zone invalid.clock
        invalid.stray menu.open menu.next menu.back menu.empty menu.demo
        menu.mouse menu.scroll menu.wheel menu.play menu.del menu.cancel
        menu.erase menu.replace menu.reject menu.edit menu.blank menu.invalid
        menu.existing menu.utf menu.toggle menu.armed menu.decline menu.rename
        menu.launch menu.geometry ui.latin ui.cyrillic ui.empty ui.dot
        ui.space ui.colon ui.slash ui.backslash ui.limit ui.truncated
        ui.badutf ui.zero ui.letterbox ui.aspect ui.edge ui.unknown
        ui.bar ui.record rate.p1 rate.p2 rate.p3 rate.p4
        rate.p5 rate.m1 rate.m2 rate.m3 rate.m4 rate.m5
        rate.m6 rate.m7 rate.m8 rate.m9 rate.m10 rate.m11
        rate.m12 rate.m13 rate.m14 rate.m15 rate.m16 rate.m17
        rate.m18 button.home button.prev button.slower button.reverse button.pause
        button.play button.faster button.next button.exit)
    add_test(NAME video.${scenario} COMMAND test_video "${scenario}")
    string(APPEND quick_index "video\t$<TARGET_FILE:test_video>\t${scenario}\n")
    set_tests_properties(video.${scenario} PROPERTIES LABELS "atomic;wave0;video;batch_video" TIMEOUT 5)
endforeach()
add_custom_target(quick_video_data DEPENDS test_video reht2_delivery reht2_trip)

add_executable(test_access access.cpp)
target_link_libraries(test_access PRIVATE reht2_session reht2_sim reht2_assets reht2_directory reht2_presentation)
foreach(scenario IN ITEMS
        post.fresh post.invalid post.single post.inner post.exit post.decline
        post.approach post.hold post.gap post.skip post.legal post.late
        post.loss post.expiry post.once_legal post.after post.text post.repeat
        post.turn post.loop post.rescued post.wreck post.slow post.stale
        post.promote post.history post.clock post.quiet post.away post.late_order
        post.compliance post.disabled post.clear post.cycle post.u_turn air.alone
        air.sign air.garage air.paint air.brake air.cop air.fine
        air.forgive air.radio air.stopped air.attack air.direct air.escape
        air.hide air.shelter air.stationary air.duration air.burst air.cover
        air.angle air.label air.renew air.cancel air.cease air.depart
        cargo.exact cargo.malformed cargo.exit cargo.offer cargo.bad_room cargo.bad_mark
        cargo.empty cargo.duplicate cargo.loading cargo.started cargo.cancel cargo.reject
        cargo.return cargo.permit cargo.exit_post cargo.intact cargo.movement cargo.warning
        cargo.fire cargo.copy cargo.detach cargo.hits cargo.evidence cargo.invoice
        cargo.release manifest.second manifest.partial manifest.timer manifest.revoke manifest.only
        manifest.first manifest.deadline manifest.cancel manifest.loss manifest.robbed manifest.legal
        manifest.refresh manifest.off_axis manifest.behind manifest.delivered manifest.premium manifest.again
        manifest.final yard.late yard.crate yard.gem yard.tractor yard.no_self
        yard.early yard.inspect yard.receiver yard.elsewhere yard.display yard.stale
        yard.height yard.missing yard.same_money yard.purchase yard.rotate room.bad
        room.multiple room.title room.unrelated room.wrong_type room.tunnel room.portal
        room.bridge room.outside room.reverse room.dry room.level room.water
        room.bank room.edge room.other_bank panel.sign panel.hidden panel.hint
        panel.police panel.attack
        grid.truncated grid.excess grid.absent grid.endian grid.middle grid.corner
        grid.split grid.edge grid.seam grid.north grid.west grid.south
        grid.east grid.nan grid.point grid.budget grid.vertex grid.diagonal
        grid.lower grid.upper grid.continuity grid.support grid.bridge grid.mesh
        grid.origin grid.lake grid.indices grid.atlas
        live.empty_sink live.empty_funds live.dry live.sink live.funds live.release
        live.once live.notice live.double live.tunnel live.warning live.clock
        live.turn live.offer)
    add_test(NAME access.${scenario} COMMAND test_access "${scenario}")
    string(APPEND quick_index "access\t$<TARGET_FILE:test_access>\t${scenario}\n")
    set_tests_properties(access.${scenario} PROPERTIES LABELS "atomic;wave0;access;batch_access" TIMEOUT 5)
endforeach()
add_custom_target(quick_access_data DEPENDS test_access reht2_delivery reht2_trip)

add_executable(test_roadside roadside.cpp)
target_link_libraries(test_roadside PRIVATE reht2_session reht2_sim reht2_assets reht2_directory reht2_presentation)
foreach(scenario IN ITEMS
        pads.layout pads.sparse pads.nostock pads.no_dry pads.no_liquid pads.no_legal
        pads.duplicate pads.past_edge pads.last pads.empty_name pads.type pads.inf
        pads.nan pads.yaw pads.later pads.overflow pads.zero pads.finite
        pads.roles pads.target pads.legal pads.fuel pads.serial pads.distinct
        pads.seed pads.change pads.weights pads.unknown
        pads.near_buyer pads.no_buyer pads.other_buyer pads.no_town near.inside near.edge
        near.outside near.above near.above_edge near.trailer near.side near.height
        near.same near.expired near.before near.zero near.inf near.empty
        near.occupied near.own near.repeat near.spent near.unknown near.wrong
        near.marker near.park near.remote near.closer near.tie near.vertical
        life.first life.immediate life.clock life.back life.overflow life.wrong
        life.age life.live life.protected life.limit life.edge life.far
        life.near life.vacant life.refill life.repeat life.unique life.parked
        life.expired life.nearby life.recycle life.dropped life.stale life.loaded
        life.permanent life.cannot_twice life.busy life.invalid life.model life.id
        life.kind life.position card.offer card.small card.car card.capacity
        card.price card.tank card.dry card.general card.waiting card.deadline
        card.ticket card.origin card.receiver card.time card.slot card.integrity
        card.free card.paid card.stale card.once card.profile card.zero
        card.serial card.node card.target card.end card.fuel card.goods
        card.marker card.empty card.trailer card.future card.radius card.z
        card.invalid card.stale_time card.no_rate card.volume card.wrong_body card.too_far
        route.ok route.from route.target route.edition route.cost route.store
        route.height route.road route.off route.shoulder route.yaw route.reverse
        route.cabin route.far route.fuel route.pump route.other route.node
        route.marker route.empty route.short route.wrong route.stop route.sold
        route.close route.isolated route.short_gap route.missing
        route.minor route.edge10 route.exact10 route.outside10
        route.bad_map route.mismatch route.bad_goal route.bad_filter
        drive.accepted drive.ticket
        drive.clock drive.amount drive.income drive.no_prize drive.nominal drive.once
        drive.duplicate drive.precheck drive.wrong drive.origin drive.target drive.remote
        drive.trailer drive.early drive.paid drive.no_win drive.single drive.streak
        drive.closed drive.balance drive.clock_end drive.restored drive.abandon drive.loss
        drive.expiry
        panel.crate panel.price panel.free panel.unhook panel.amount panel.empty panel.loaded)
    add_test(NAME roadside.${scenario} COMMAND test_roadside "${scenario}")
    string(APPEND quick_index "roadside\t$<TARGET_FILE:test_roadside>\t${scenario}\n")
    set_tests_properties(roadside.${scenario} PROPERTIES LABELS "atomic;wave0;roadside;batch_roadside" TIMEOUT 5)
endforeach()
add_custom_target(quick_roadside_data DEPENDS test_roadside reht2_delivery reht2_trip)

add_executable(test_pursuit pursuit.cpp)
target_link_libraries(test_pursuit PRIVATE reht2_session reht2_sim reht2_presentation)
foreach(scenario IN ITEMS
    fly.clear fly.stationary fly.inside fly.absent fly.reverse fly.launch
    fly.climb fly.far fly.range fly.lost fly.facing fly.pace
    fly.contact fly.hold fly.limit fly.timeout fly.tunnel fly.emerge
    fly.before fly.obey fly.fire fly.follow fly.once fly.shelter
    fly.release fly.leave fly.ground fly.retry fly.new patrol.paint
    patrol.limit patrol.below patrol.siren patrol.pass patrol.one patrol.ceiling
    patrol.first patrol.repeat patrol.intercept patrol.lost patrol.handback patrol.collect
    patrol.depart patrol.paid fire.absent fire.truce fire.escort fire.released
    fire.demand fire.civilian fire.other fire.departed fire.crash fire.bridge
    fire.far fire.edge fire.slow fire.left fire.right fire.behind
    fire.backing fire.police fire.disabled fire.off fire.warning fire.distant
    fire.wall fire.over fire.shield fire.clear fire.nearest fire.hit
    fire.cooldown fire.interval fire.deterministic fire.cease fire.surrender block.right
    block.behind block.opposite block.far block.side block.above block.free
    block.other block.pass block.queue block.recover block.wall block.early
    block.still block.turn block.slow block.limit block.resume glass.invalid
    glass.zero glass.hot glass.rare glass.wear glass.plate glass.engine
    glass.again glass.cap glass.repair glass.restore glass.suppress seize.same
    seize.legal seize.car seize.mixed seize.far seize.amount seize.cargo
    seize.street seize.order seize.once seize.none seize.reason loss.last
    loss.restore loss.poor loss.denied loss.burnt loss.event loss.rpm
    loss.cargo loss.save loss.off loss.fuel loss.once loss.exact
    loss.paid loss.repair loss.repeat loss.resume roll.flat roll.bank
    roll.air roll.invalid roll.front roll.light roll.return roll.car
    roll.corner roll.right roll.roof roll.roof_stop roll.reverse roll.side
    roll.once roll.contacts roll.off roll.yaw roll.slide roll.moving
    roll.clock roll.land roll.stop roll.no_repeat roll.throttle roles.civil
    roles.police roles.duplicate roles.ordinary roles.truck roles.wrong roles.stationary
    roles.bad_speed roles.slot roles.duties roles.identity roles.repeat roles.signal
    roles.target roles.separate roles.dealer roles.owner roles.criminal
    keys.braking keys.unknown keys.buttons keys.gear keys.long keys.both
    keys.load keys.launch keys.recent keys.delay keys.held keys.gearbox
    keys.ramp keys.ctrl keys.bounds keys.release keys.career keys.career_short
    keys.career_crc keys.career_mask keys.trip_short keys.trip_crc keys.trip_version keys.trip
    button.unloaded button.other button.0 button.1 button.2 button.3
    button.4 button.5 button.6 button.7 button.8 button.f5
    button.f6 button.f8 button.f9 button.f10 button.f11 button.f12)
    add_test(NAME pursuit.${scenario} COMMAND test_pursuit "${scenario}")
    string(APPEND quick_index "pursuit\t$<TARGET_FILE:test_pursuit>\t${scenario}\n")
    set_tests_properties(pursuit.${scenario} PROPERTIES LABELS "atomic;wave0;pursuit;batch_pursuit" TIMEOUT 5)
endforeach()
add_custom_target(quick_pursuit_data DEPENDS test_pursuit reht2_delivery reht2_trip)

add_executable(test_soundscape soundscape.cpp)
target_link_libraries(test_soundscape PRIVATE reht2_presentation reht2_formats reht2_session)
foreach(scenario IN ITEMS
    deck_mouse deck_plus deck_scale deck_gap deck_hover
    tyre_unsupported tyre_abs tyre_locked tyre_spinning tyre_loose space_reverse space_exit
    riff_short riff_extended riff_extbytes riff_format riff_fact riff_frames riff_toolong
    riff_pad riff_unknown riff_unaligned riff_padcut riff_padding riff_extra riff_repeat
    riff_tag riff_list riff_outside riff_odd riff_oddcut
    deck_empty deck_unavailable deck_limit deck_rate deck_duration deck_invalid deck_typo
    deck_closed deck_index deck_prev deck_next deck_pause deck_resume deck_position
    deck_clear deck_skip deck_ratehalf deck_loop deck_boundary deck_rewind deck_seek
    deck_zero deck_full deck_leading deck_large deck_freeze deck_nested deck_nav
    deck_cancel deck_apply deck_low deck_high deck_list deck_switch deck_cursor
    deck_panel deck_render
    profile_width profile_empty profile_truncated profile_flipped profile_long profile_reject profile_position
    profile_paused profile_levels profile_editing profile_draft profile_changed profile_missing profile_content
    profile_same
    motor_off motor_start motor_stop motor_spin motor_truck motor_car motor_loop
    motor_idle motor_load motor_gas motor_jeep motor_pitch motor_cabin motor_mute
    motor_shift motor_repeat motor_switch motor_reset motor_inactive motor_cutoff
    tyre_air tyre_contact tyre_stationary tyre_edge tyre_threshold tyre_over tyre_off
    tyre_mix tyre_hard tyre_surface tyre_dirt tyre_lift tyre_reverse tyre_lateral
    tyre_kerb tyre_wet tyre_dry tyre_neutral tyre_spin
    hit_soft hit_hard hit_left hit_right hit_wall hit_land hit_gentle
    hit_ignore hit_peak hit_combine hit_equal hit_hold hit_replace hit_release
    hit_burn hit_out hit_blast hit_again
    space_rear space_right space_left space_orbit space_height space_close space_range
    space_faint space_horn space_patrol space_rotor space_roof space_reject space_duplicate
    space_near space_order space_cross space_follow space_cabin space_replace space_continuous
    space_away space_reflection space_outside space_bound space_priority space_sort
    signal_pager signal_radar signal_camera signal_shop signal_fuel signal_heavy signal_light
    signal_upgrade signal_lift signal_cab signal_both signal_replace signal_duck signal_recover
    signal_water signal_night signal_inside signal_weather signal_master signal_track signal_player
    signal_silence signal_clip signal_negative
    wheel_left wheel_right wheel_cap wheel_gain wheel_disabled wheel_discard wheel_ignore
    wheel_short wheel_hold wheel_override wheel_expiry wheel_landing wheel_wall wheel_braking
    wheel_air wheel_kerb wheel_slope wheel_opposite wheel_small
    queue_empty queue_wrap queue_full queue_frames queue_odd queue_stereo queue_short)
    add_test(NAME soundscape.${scenario} COMMAND test_soundscape "${scenario}")
    string(APPEND quick_index "soundscape\t$<TARGET_FILE:test_soundscape>\t${scenario}\n")
    set_tests_properties(soundscape.${scenario} PROPERTIES LABELS "atomic;wave0;soundscape;batch_soundscape" TIMEOUT 5)
endforeach()
add_custom_target(quick_soundscape_data DEPENDS test_soundscape reht2_delivery reht2_trip)

add_executable(test_menu menu.cpp)
target_link_libraries(test_menu PRIVATE reht2_session reht2_sim reht2_presentation)
foreach(scenario IN ITEMS
    entry_logo entry_timeout entry_skip entry_click entry_repeat entry_reset entry_disabled entry_empty
    entry_resume entry_skipload entry_wrap entry_cycle entry_exit entry_cancel entry_back entry_close
    entry_focus entry_help entry_scroll entry_wheel entry_credits entry_tab entry_hint entry_start
    pointer_hover pointer_key pointer_tab pointer_disabled pointer_resume pointer_start pointer_gap
    pointer_edge pointer_left pointer_right pointer_scale pointer_tall pointer_wide pointer_bar pointer_nan
    pointer_hidden pointer_double pointer_through pointer_blocked pointer_scrolled setup_trailer setup_passive
    setup_civilians setup_paint setup_model setup_last setup_missing setup_cancel setup_switch setup_traffic
    setup_low setup_fair setup_day setup_locale setup_undo setup_free setup_quality setup_sound setup_camera
    setup_lite setup_revert setup_pump setup_shop setup_charge setup_debt setup_twice setup_manual
    remap_manual remap_default remap_capture remap_cancel remap_conflict remap_reserved remap_repeat remap_gas
    remap_released remap_help remap_reset remap_undo remap_unused remap_combination remap_empty remap_bad
    remap_num remap_scancodes remap_inverse remap_confirm remap_prompt remap_steam remap_gog prefs_fixed
    prefs_order prefs_save prefs_keys prefs_quality prefs_rules prefs_null prefs_short prefs_long
    prefs_corrupt prefs_version prefs_magic prefs_slot prefs_variant prefs_flow prefs_empty prefs_day
    prefs_rain prefs_lod prefs_flags prefs_duplicate prefs_invalid prefs_reserved prefs_refuse shift_neutral
    shift_automatic shift_bottom shift_up shift_down shift_all shift_top shift_s shift_first shift_x
    shift_exit shift_moving shift_off shift_dry shift_restart shift_reset shift_both shift_sharp shift_speed
    shift_release shift_horn shift_brake shift_back shift_load physics_max physics_invalid physics_free
    physics_locked physics_opposite physics_coast physics_tach physics_fuel physics_gear60 physics_gear120
    physics_gear240 physics_begin physics_continue physics_interrupt physics_reset physics_restore
    physics_speed physics_rpm physics_cut physics_release tape_old tape_careerold tape_off tape_careeroff
    tape_careergear tape_careerflags tape_careerv1 tape_gear tape_flags tape_v1 tape_reserved tape_invalid
    tape_rle tape_split tape_cut render_logo render_help render_keyboard render_bottom render_about
    render_active render_wide render_tall render_start
    terminal_offset terminal_limit terminal_far terminal_height terminal_plain terminal_other
    terminal_wrong terminal_town terminal_key terminal_once)
    add_test(NAME menu.${scenario} COMMAND test_menu "${scenario}")
    string(APPEND quick_index "menu\t$<TARGET_FILE:test_menu>\t${scenario}\n")
    set_tests_properties(menu.${scenario} PROPERTIES LABELS "atomic;wave0;menu;batch_menu" TIMEOUT 5)
endforeach()
add_custom_target(quick_menu_data DEPENDS test_menu reht2_delivery reht2_trip)

add_executable(test_lamps lamps.cpp)
target_link_libraries(test_lamps PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
    input_key input_repeat input_count input_output input_normal input_press input_pause input_locked
    input_focus input_reset input_reverse input_physical cab_ready cab_service cab_loaded cab_attached cab_empty
    cab_together cab_recouple cab_held cab_deadline cab_release cab_drive cab_stop cab_backward cab_loose
    cab_wear cab_loss cab_lamp cab_edge cab_clear cab_trigger tape_old tape_train tape_truck tape_first
    tape_reload tape_speed tape_repeat tape_off tape_badge tape_gear tape_start tape_version tape_corrupt
    tape_bad tape_unknown tape_pedal tape_turn tape_trailing tape_reserved tape_mixed)
    add_test(NAME lamps.${scenario} COMMAND test_lamps "${scenario}")
    string(APPEND quick_index "lamps\t$<TARGET_FILE:test_lamps>\t${scenario}\n")
    set_tests_properties(lamps.${scenario} PROPERTIES LABELS "atomic;wave0;lamps;batch_lamps" TIMEOUT 5)
endforeach()
add_custom_target(quick_lamps DEPENDS test_lamps)

add_executable(test_hitch hitch.cpp)
target_link_libraries(test_hitch PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
    wrong_tractor wrong_trailer unknown_type swapped_rig no_rear no_front
    invalid_height bad_geometry empty_mass class capacity tanker
    platform shift right_axis rotate zero_driver missing
    nan_pose distance_equal distance_over height_in_distance height_equal height_fail
    direction_inside direction_outside opposite priority catalogue bad_variant
    owner wrong_owner release takeover cannot_park_linked lamp
    lamp_recouple wait_time wait_range wait_freight saddle_empty saddle_full
    saddle_loose straight reverse offtracking straighten seam
    jackknife break_distance break_equal break_pitch break_roll tilt_inside
    free_roll free_stop wall bridge nonfinite keys
    take_back take_far take_first take_timer take_deliver loaded_turn
    drop_mass preserve_deadline keep_damage free_hud loaded_hud no_pay
    loose_expiry loose_drop late_rejoin finish rejoin_finish reverse_key
    reverse_lockout reverse_brake reverse_steer moving_release bad_share bad_axle
    rear_wheels seat_load axle_load rear_brake no_rear_drive clear_axle
    wheel_session save_approach save_loose save_cycle save_table save_wrong_magic
    save_turn
    search_free search_nearest search_tie search_range remove_empty preserve_loaded preserve_owned)
    add_test(NAME hitch.${scenario} COMMAND test_hitch "${scenario}")
    string(APPEND quick_index "hitch\t$<TARGET_FILE:test_hitch>\t${scenario}\n")
    set_tests_properties(hitch.${scenario} PROPERTIES LABELS "atomic;wave0;hitch" TIMEOUT 5)
endforeach()
add_custom_target(quick_hitch_data DEPENDS test_hitch reht2_delivery)

add_executable(test_oil oil.cpp)
target_link_libraries(test_oil PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
    four distinct numbers codes column unpriced short
    infinite sphere outside driveway apron remote deck
    no_event no_way wrong_end other_town tractor orphan single
    van car tanker dry mixed illegal stale
    duplicate mass volume partial time tariff value
    gross_mass dry_rate primary opposite sweep wrong_lane bridge
    wrong_pump local terminal once first behind loss
    total deadline late parked cancel stable normal_edge
    normal_hit tilt_edge tilt_hit tilt_low invalid dry_hit heat
    heat_offset barrier empty_barrier repeat clock deterministic lag
    fires all tail skip take_far take_wait take_clock
    turn park recover loose below ignite detach_fire
    cool arrive take_arrive damaged_arrive
    pump_manual pump_sweep pump_once pump_full pump_other pump_arcade pump_balance
    heat_delay heat_inside heat_safe heat_reset heat_high)
    add_test(NAME oil.${scenario} COMMAND test_oil "${scenario}")
    string(APPEND quick_index "oil\t$<TARGET_FILE:test_oil>\t${scenario}\n")
    set_tests_properties(oil.${scenario} PROPERTIES LABELS "atomic;wave0;oil" TIMEOUT 5)
endforeach()
add_custom_target(quick_oil_data DEPENDS test_oil reht2_delivery)

add_executable(test_haulage haulage.cpp)
target_link_libraries(test_haulage PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
    road_exact road_zero road_rate road_under road_at road_long
    road_once road_bill road_loss road_split road_corner road_first
    road_grade road_deck road_compact road_far road_enter road_above
    road_leave road_band road_wake road_local road_curve road_partial
    road_align road_invalid pick_issued pick_dead pick_noid pick_badprice
    pick_integrity pick_same pick_slot pick_address pick_badclock pick_receiver
    pick_detached pick_missing pick_space pick_over pick_first pick_none
    pick_car pick_wrong pick_gone pick_stale pick_invalid pick_other
    pick_city pick_time pick_retry pick_replay pick_quote pick_open
    pick_hours pick_spread life_reassign life_player life_id life_city
    life_empty life_pause life_silent life_retry life_pair life_sides
    life_double life_order life_timeout life_nopay life_tie life_start
    life_busy life_roster life_hire life_desk life_future life_profile
    life_bankrupt life_overflow life_near life_invalid life_expense life_fractions
    life_edge life_earned life_prize life_release life_once life_replay
    life_next life_multi life_chain race_pair race_late race_cut
    race_live race_board race_overlap race_staff race_block race_wages race_staff_paid race_restore
    race_debit race_locked race_lot race_early race_cross race_again
    race_paid race_award race_owner race_free race_chain file_waiting
    file_short file_long file_profile file_empty file_count file_owner
    file_foreign file_town file_wrong file_ready file_future file_active
    file_code file_target file_cargo file_marks file_solo file_due
    file_progress file_travel file_nan file_price file_loss file_speed
    file_xyz file_yaw file_area file_mode file_band file_odometer
    file_coord file_still file_receiver file_crc)
    add_test(NAME haulage.${scenario} COMMAND test_haulage "${scenario}")
    string(APPEND quick_index "haulage\t$<TARGET_FILE:test_haulage>\t${scenario}\n")
    set_tests_properties(haulage.${scenario} PROPERTIES LABELS "atomic;wave0;haulage" TIMEOUT 5)
endforeach()
add_custom_target(quick_haulage_data DEPENDS test_haulage reht2_delivery)

add_executable(test_swap swap.cpp)
target_link_libraries(test_swap PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
    pick_self pick_zero pick_world pick_guest pick_unknown pick_stale
    pick_decline pick_closed pick_failed pick_scarce pick_foreign pick_town
    pick_pool pick_empty pick_none pick_unsupplied pick_road pick_start
    pick_once pick_changed pick_late pick_idle pick_parked pick_same
    pair_player pair_worker pair_employee pair_cash pair_credit pair_terms
    pair_assets pair_licence pair_clock pair_position pair_velocity pair_route
    pair_ticket pair_due pair_quote pair_load pair_motion pair_camera
    pair_logo pair_icon pair_world pair_duplicate pair_locked pair_dismiss
    pair_busy pair_rank pair_rate pair_receipt pair_clear pair_back
    pair_cycle pair_three move_zero move_long move_gas move_brake
    move_turn move_vehicle move_cargo move_nan move_wait move_reverse
    move_stop move_pause move_right move_near move_left move_drive
    move_local move_travel move_clock move_auto move_wages move_both
    move_fuel move_odo move_reset move_split move_hand move_keys
    move_stay move_second move_resume end_deadline end_expire end_staff
    end_both end_double end_tick end_pay end_credit end_stop
    end_marker end_park end_repeat end_dismiss end_new end_worker_again
    save_version save_prior save_read save_repeat save_control save_exchange
    save_motion save_identity save_small save_huge save_tools save_cargo
    save_gear save_speed save_park save_active save_ticket save_width
    save_infinite save_pose save_count save_tail save_world save_missing
    save_account save_self save_variant save_type save_slot save_equip
    save_fuel save_damage save_engine save_fire save_checksum)
    add_test(NAME swap.${scenario} COMMAND test_swap "${scenario}")
    string(APPEND quick_index "swap\t$<TARGET_FILE:test_swap>\t${scenario}\n")
    set_tests_properties(swap.${scenario} PROPERTIES LABELS "atomic;wave0;swap" TIMEOUT 5)
endforeach()
add_custom_target(quick_swap_data DEPENDS test_swap reht2_delivery)

add_executable(test_encounter encounter.cpp profile_book.cpp)
target_link_libraries(test_encounter PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
    pair_zero pair_order pair_duplicate pair_owner pair_index pair_mass
    pair_invalid pair_speed pair_many pair_empty pair_one pair_open
    pair_stop pair_sedan pair_sweep pair_follow pair_bridge pair_under
    pair_all pair_time pair_tie pair_peak pair_remove pair_tick
    pair_impulse pair_position pair_contact pair_energy pair_momentum pair_stick
    pair_exchange pair_third pair_release pair_again pair_turn pair_rest
    pair_push cab_gate cab_cut cab_after cab_gate_save cab_rival
    cab_foreign cab_bill cab_pass cab_over cab_glance cab_pre
    cab_specs cab_slot cab_resist cab_pair cab_fraction cab_two
    cab_delta cab_weight cab_stop cab_length cab_gap cab_odometer
    cab_wages cab_human cab_staff cab_price cab_segment cab_later
    cab_once cab_swap cab_history cab_tools cab_return cab_resume
    loss_two loss_save loss_again loss_player loss_amount loss_staff
    loss_time loss_charge save_old save_live save_again save_swap
    save_out save_empty save_many save_loss save_future save_zero
    save_owner save_actor save_time save_normal save_inf save_impulse
    save_point save_force save_other save_size save_missing save_order
    save_foreign save_unit save_version end_long end_miles end_restore
    end_carry end_ready end_grid end_relay live_first bind_busy
    bind_pair bind_same bind_bad end_wins bind_cash bind_wins
    bind_past bind_specs bind_goods bind_future end_next bind_early
    bind_idle bind_wrong live_shared live_load live_dual live_pair
    live_force live_cargo live_hud live_cash live_private live_common
    end_wrong end_classic end_stale end_changed end_end end_pre
    end_clock end_once end_cash end_account end_earned end_credit
    book_checksum book_null book_limit book_tail book_short book_tag
    book_version book_current book_active book_count book_name book_logo
    book_sound book_slots book_quick book_future book_empty book_size
    book_payload book_rhtc book_duplicate book_sequence book_order user_empty
    user_anonymous user_missing user_blank user_control user_utf8 user_surrogate
    user_overlong user_partial user_chars user_limit user_duplicate user_active
    user_cancel user_protect user_level user_icon user_key slot_missing
    slot_empty slot_capacity slot_label user_settings user_isolate user_split
    user_remove user_other slot_sorted slot_duplicate slot_replace slot_fast
    slot_restore exit_empty exit_desktop exit_twice exit_lock exit_cancel
    exit_no exit_slots exit_back exit_exists exit_save exit_once)
    add_test(NAME encounter.${scenario} COMMAND test_encounter "${scenario}")
    string(APPEND quick_index "encounter\t$<TARGET_FILE:test_encounter>\t${scenario}\n")
    set_tests_properties(encounter.${scenario} PROPERTIES LABELS "atomic;wave0;encounter" TIMEOUT 5)
endforeach()
add_custom_target(quick_encounter_data DEPENDS test_encounter reht2_delivery)

add_executable(test_intervention intervention.cpp)
target_link_libraries(test_intervention PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
        invoice.ordinary invoice.concealed invoice.blank invoice.bad_factor invoice.clean invoice.boundary
        invoice.cargo invoice.wanted invoice.roll invoice.invalid invoice.both invoice.later
        invoice.same invoice.sum invoice.radar invoice.low invoice.middle invoice.fast
        invoice.bribe invoice.bits invoice.expiry invoice.forgive price.waive price.clear
        price.escort price.detain price.truce price.attack price.small price.ten
        price.exact price.hundred price.cheap price.invalid price.unknown price.negative
        service.channel service.id service.cost service.invalid service.target service.no_debt
        service.refuse service.guard service.repeat service.refresh service.waive service.deny
        service.missing service.detain service.release service.honest service.attack service.lie
        service.pact service.cheat service.lock service.revision service.distance threat.cash
        threat.far threat.empty threat.no_car threat.cover threat.invalid threat.entry
        threat.grace threat.fast threat.reverse threat.pursue threat.edge threat.escape
        threat.police threat.gone threat.new threat.surrender threat.repeat manifest.all
        manifest.partial manifest.receipt manifest.again manifest.cancel manifest.robbed trip.detain
        trip.cycle trip.attack trip.retarget trip.delay trip.clear trip.refuse
        trip.seize trip.mixed trip.far trip.broken trip.pass trip.check
        trip.once trip.poor trip.quote trip.pact trip.cheat trip.guard
        trip.robbed trip.repeat trip.auto trip.invalid trip.channel trip.blocked
        trip.wanted trip.register trip.wrong_slot trip.legal trip.no_debt trip.no_rival
        trip.abort trip.off trip.end trip.again trip.deny
        trip.hud_demand trip.hud_truce trip.hud_guard trip.hud_held trip.hud_end
        trip.expiry trip.haggling trip.exact trip.far_target pursuit.call
        pursuit.repeat pursuit.ignore pursuit.away pursuit.return pursuit.once pursuit.post)
    add_test(NAME intervention.${scenario} COMMAND test_intervention "${scenario}")
    string(APPEND quick_index "intervention\t$<TARGET_FILE:test_intervention>\t${scenario}\n")
    set_tests_properties(intervention.${scenario} PROPERTIES LABELS "atomic;wave0;intervention" TIMEOUT 5)
endforeach()
add_custom_target(quick_intervention_data DEPENDS test_intervention reht2_delivery)

add_executable(test_field field.cpp)
target_link_libraries(test_field PRIVATE reht2_formats reht2_assets reht2_session reht2_sim reht2_directory reht2_memory)
foreach(scenario IN ITEMS
    stage_ticket stage_seed stage_due stage_identity stage_course stage_empty stage_clock stage_stream
    stage_grid stage_entrant stage_pose stage_drive stage_load stage_career stage_ledger stage_copy stage_hold
    stage_again away_clock away_start away_distance away_rate away_separate away_single away_traffic away_quiet
    away_reserve away_occupied away_unknown away_variant back_ticket back_age back_time back_seed back_board
    back_grid back_identity back_licence back_pose back_local back_radio back_price back_tick back_place
    back_progress back_again back_deadline back_repeat late_wait late_reserved late_launch late_peer late_start
    late_cab late_ticket late_radio late_place late_move anon_peer anon_start anon_cab anon_ticket anon_radio
    anon_place anon_move orders_yield orders_repeat orders_still orders_dump orders_cargo orders_absent
    orders_out reject_ticket reject_vehicle reject_cargo reject_deadline reject_origin reject_target
    reject_length reject_time reject_unfinished reject_duplicate reject_lost reject_wrong_driver transfer_drop
    transfer_new transfer_worker transfer_wallet transfer_save transfer_tick transfer_return transfer_grid
    transfer_second paid_arrival paid_title paid_charge paid_victor paid_time paid_other paid_free
    paid_competitor paid_history paid_orders remote_arrival remote_title remote_charge remote_victor remote_time
    remote_other remote_free remote_competitor remote_history remote_orders victory_known victory_forecast
    victory_ledger victory_winner victory_clock victory_award victory_payment victory_rank victory_result
    victory_bonus victory_valid victory_streak victory_history victory_save victory_once loss_known
    loss_forecast loss_ledger loss_winner loss_clock loss_award loss_payment loss_rank loss_result loss_bonus
    loss_valid loss_streak loss_history loss_save loss_once previous_known previous_forecast previous_ledger
    previous_winner previous_clock previous_award previous_payment previous_rank previous_result previous_bonus
    previous_valid previous_streak previous_history previous_save previous_once
    radio_fresh radio_changed radio_retained radio_reset radio_retry radio_paid radio_cost
    radio_retired radio_absent radio_closed radio_once radio_rollback radio_charged radio_tick
    radio_duplicate abort_close abort_carry abort_elapsed abort_cab abort_ready abort_ticket
    abort_charge abort_history abort_next abort_winner abort_late abort_same)
    add_test(NAME field.${scenario} COMMAND test_field "${scenario}")
    string(APPEND quick_index "field\t$<TARGET_FILE:test_field>\t${scenario}\n")
    set_tests_properties(field.${scenario} PROPERTIES LABELS "atomic;wave0;field;batch_field" TIMEOUT 5)
endforeach()
add_custom_target(quick_field DEPENDS test_field)

add_executable(test_handover handover.cpp)
target_link_libraries(test_handover PRIVATE reht2_formats reht2_assets reht2_session reht2_sim reht2_directory reht2_memory)
foreach(scenario IN ITEMS
    board_occupied board_anonymous board_future board_after board_before board_missing
    board_tanker board_unknown board_alias board_column board_target board_body
    board_capacity board_mass board_volume board_amount board_rate board_price
    board_duration board_lost board_nan board_high board_low board_damage
    board_limit board_renewed board_release board_accepted tape_overflow tape_maximum
    tape_name tape_aim_missing tape_aim_gate tape_aim_town tape_same_tick tape_contract
    tape_pending tape_zero tape_compressed tape_bytes gear_bad_gear gear_too_fast
    gear_nan gear_reverse gear_idle gear_preserve gear_automatic gear_rpm
    gear_no_step take_unbound take_offered take_outsider take_self take_world_id
    take_zero take_copy take_closed take_untouched take_twice take_independent
    take_account take_employee take_money take_garage take_licence take_incoming
    take_contract take_terms take_pose take_speed take_outgoing take_deadline
    take_distance take_fuel take_wear take_saved take_resume reject_x
    reject_y reject_level reject_heading reject_wheel reject_yaw_rate reject_gear
    reject_speed reject_missing reject_past reject_later reject_far reject_rate
    reject_origin reject_target reject_product reject_mass reject_damage reject_unloaded
    reject_clock reject_prior reject_stale join_ticket join_receipt join_damage
    join_clock join_deadline join_engine join_moving join_position join_load
    join_weight join_rate join_account join_event join_duplicate join_reload
    back_before back_accel back_travel back_credit back_odometer back_tyres
    back_fuel back_reassign back_pose back_immediate back_depot back_condition
    back_integrity back_clock back_no_bonus back_continue empty_yard empty_park
    empty_save empty_wait empty_return empty_drive end_drop end_loss
    end_paid end_penalty end_licence end_released end_ledger end_worker
    end_once end_save end_terminal)
    add_test(NAME handover.${scenario} COMMAND test_handover "${scenario}")
    string(APPEND quick_index "handover\t$<TARGET_FILE:test_handover>\t${scenario}\n")
    set_tests_properties(handover.${scenario} PROPERTIES LABELS "atomic;wave0;handover;batch_handover" TIMEOUT 5)
endforeach()
add_custom_target(quick_handover DEPENDS test_handover)

add_executable(test_continuity continuity.cpp)
target_link_libraries(test_continuity PRIVATE reht2_formats reht2_assets reht2_session reht2_sim reht2_directory reht2_memory)
foreach(scenario IN ITEMS
    journal_begin journal_save journal_load journal_parked journal_pilot
    journal_positive journal_negative journal_throttle journal_brake journal_reverse
    journal_neutral journal_drive journal_horn journal_load_edge journal_drop_edge
    journal_selector journal_both journal_park_change journal_steer_change journal_action_change
    journal_pilot_change journal_horn_change journal_duplicate journal_count journal_overflow_ticks
    journal_compression journal_pending journal_initial journal_boundary journal_open_end
    journal_history journal_continue journal_noncanonical event_business event_help
    event_channel event_shop event_visit event_device event_receipt
    event_newest event_ticket_large event_gate_big event_old_order event_bad_option
    event_bogus event_negative event_long event_garbage event_empty
    event_embedded event_invalid_device event_bad_cancel event_bad_shop event_limit
    event_at_zero event_at_end event_while_parked damage_null damage_short
    damage_truncate damage_half damage_trailer damage_orphan damage_crc
    damage_version damage_magic damage_opening damage_flags damage_pending
    damage_visited damage_pickup damage_aim damage_far damage_vehicle
    damage_company_size damage_runs damage_events damage_ticks damage_no_ticks
    damage_no_runs damage_total damage_run_zero damage_run_long damage_steer
    damage_selector damage_throttle damage_brake damage_action damage_bits
    damage_alias damage_command_time damage_command_order damage_command_size damage_command_name
    damage_command_arg damage_empty_data damage_endianness drive_front drive_side
    drive_back drive_angled drive_tangent drive_close drive_boundary
    drive_outside drive_level drive_upper drive_lower drive_wrong_range
    drive_nan_x drive_nan_yaw drive_nan_speed drive_fast drive_backward_brake
    drive_left drive_right drive_balance drive_go_north drive_alignment
    drive_loop drive_reverse_approach route_short route_high route_far
    route_start route_middle route_end route_stationary route_yaw
    route_time route_distance route_speed route_cap route_no_jump
    route_invalid_town route_bad_code route_wrong_town route_after_start route_too_close
    route_empty_grade route_early route_missing_product route_stale route_no_plan
    route_no_receiver route_no_slot route_bad_vehicle route_at_gate route_due
    route_updated dispatch_available dispatch_ready dispatch_licence dispatch_occupied
    dispatch_launch dispatch_bill dispatch_departure dispatch_parked dispatch_dismissal
    dispatch_exchange dispatch_assign dispatch_marker dispatch_speed dispatch_moving
    dispatch_money dispatch_wages dispatch_distance dispatch_deadline dispatch_payment
    dispatch_loaded dispatch_linked dispatch_retained dispatch_waiting dispatch_split
    dispatch_snapshot dispatch_restore dispatch_resume dispatch_bytes dispatch_retry
    dispatch_incompatible dispatch_wall dispatch_no_desk dispatch_overload dispatch_zero
    dispatch_obstructed dispatch_trailer dispatch_bridge dispatch_alternate
    parking_unbound parking_near parking_straight parking_outside parking_high
    parking_floor parking_blocked parking_obstacle parking_bypass parking_reversed
    parking_heading parking_steering parking_target parking_repeat parking_reset)
    add_test(NAME continuity.${scenario} COMMAND test_continuity "${scenario}")
    string(APPEND quick_index "continuity\t$<TARGET_FILE:test_continuity>\t${scenario}\n")
    set_tests_properties(continuity.${scenario} PROPERTIES LABELS "atomic;wave0;continuity" TIMEOUT 5)
endforeach()
add_custom_target(quick_continuity_data DEPENDS test_continuity reht2_delivery reht2_trip reht2_view)

add_executable(test_dispatch dispatch.cpp)
target_link_libraries(test_dispatch PRIVATE reht2_formats reht2_assets reht2_session reht2_sim reht2_directory reht2_presentation reht2_memory)
foreach(scenario IN ITEMS
    map_window map_long map_before map_past map_slope map_bridge
    map_bad_pose map_bad_marks map_bad_root map_empty_map map_vertical map_bad_last
    yard_no_target yard_receiver yard_desk yard_orphan yard_fuel yard_away
    yard_level yard_stop yard_reverse yard_braking yard_wrong_way yard_dock
    yard_left yard_right yard_north yard_forward gate_release_none gate_release_stale
    gate_release_twice gate_release_ok gate_wrong_code gate_wrong_price gate_outside gate_off
    gate_next gate_occupied gate_other gate_unbound gate_unbound_save gate_stale
    gate_empty_rival gate_bound gate_double gate_mixed gate_early gate_idle
    gate_bad_input gate_bad_wet gate_cargo gate_weight gate_time gate_locked
    gate_repeated empty_far empty_mass empty_receipt empty_initial empty_stationary
    empty_sos empty_sos_cash empty_throttle empty_clock empty_fuel empty_distance
    empty_station empty_no_load empty_no_debt empty_repeat empty_past_gate empty_past_cash
    empty_save paid_clock paid_licence paid_streak paid_reason paid_closed
    paid_exact paid_source paid_restore paid_moved paid_position paid_engine
    paid_speed paid_odometer paid_steer paid_tyres paid_fuel paid_light
    paid_cash paid_projection paid_tick paid_move paid_empty_balance paid_paid
    loss_clock loss_licence loss_streak loss_reason loss_closed loss_exact
    loss_source loss_restore loss_moved loss_position loss_engine loss_speed
    loss_odometer loss_steer loss_tyres loss_fuel loss_light loss_cash
    loss_projection loss_tick loss_move loss_empty_balance loss_lost loss_reload
    loss_retry_cash loss_retry_time flow_born flow_actor flow_patrol flow_stream
    flow_population flow_graph flow_local flow_road flow_retry_flow work_market
    work_absent work_licence work_funds work_far work_no_receiver work_no_depot
    work_bad_way work_sale work_border work_advance work_licence_used work_account
    work_available work_address work_timer work_duplicate work_roster work_income
    work_second work_wages work_driver work_busy work_time work_supply
    work_snapshot hud_empty hud_bay hud_seller hud_hire
    debt_blocked debt_idle debt_loan_limit debt_credit debt_time debt_due debt_missed debt_clock debt_save debt_restore debt_closed debt_exact debt_rescue debt_hold)
    add_test(NAME dispatch.${scenario} COMMAND test_dispatch "${scenario}")
    string(APPEND quick_index "dispatch\t$<TARGET_FILE:test_dispatch>\t${scenario}\n")
    set_tests_properties(dispatch.${scenario} PROPERTIES LABELS "atomic;wave0;dispatch" TIMEOUT 5)
endforeach()
add_custom_target(quick_dispatch_data DEPENDS test_dispatch reht2_delivery reht2_trip reht2_view)

add_executable(test_shift shift.cpp)
target_link_libraries(test_shift PRIVATE reht2_formats reht2_assets reht2_session reht2_sim reht2_directory reht2_presentation reht2_memory)
foreach(scenario IN ITEMS
    left right centre fast reverse_steer ctrl
    ctrl_off ctrl_single both brake_ramp brake_release space
    ctrl_again gas_while_turning w s ws back
    forwards horn absolute_brake cb_roundtrip shop_roundtrip no_skip
    wrong_option negative suffix prefix zero overflow
    rescue_key no_clock wrong_clock wrong_pose bad_index bad_wait
    bad_radio near repeat arcade moving outside
    priority open pause blocked_cb blocked_tow level_up
    level_down level_max level_min cancel no_quantity station_quote
    empty_bank drop_in_shop fuel_clock no_departure pump_time pump_wait
    pump_cancel pump_once pump_exact pump_early pump_resume pump_start
    pump_locked pump_ledger pump_cargo pump_use option_wrap option_scroll
    option_buy option_price option_cancel option_remove workshop_noop repair_damage
    option_repeat option_install option_unsupported shop_priority rescue rescue_sync
    rescue_repeat rescue_resume rescue_quote no_fuel poor second_call
    tow_behind no_skip_clock no_tow_finish tow_nonzero tow_stop radio_peer
    radio_off radio_select radio_cycle radio_back radio_abort radio_reject
    radio_charge radio_repeat town remote receiver wrong_gate
    bad_town short_town wrong_owner opening old_streak active
    no_order unpaid duplicate same_seed cancel_clock cancel_cash
    cancel_licence cancel_use cancel_retry cancel_other cancel_twice reset_tank
    win win_clock win_cash win_fuel win_repeat next_load
    next_town next_wrong win_quote second_win second_clock second_charge
    no_steps bad_steer bad_throttle bad_device saved_clock saved_start
    rle saved_steer saved_pedals saved_gear saved_park saved_keys
    saved_switches saved_canonical saved_extend little_endian truncated trailing
    corrupt no_buffer bad_header bad_version bad_ticks bad_stops
    bad_runs bad_keys bad_switches zero_count excess short_count
    reserved bad_gas bad_selector bad_wheel key_before key_after
    key_order key_type cb_value shop_value skip_wait switch_order
    switch_type switch_payload site_high site_far site_early site_end
    site_rotated site_small site_other site_name site_pay site_near
    site_smooth site_bounds rejoin pilot_stop portrait bonnet
    large refund idle debt title hint
    feedback timer unlit cancel_post motorist_quote motorist_cancel
    motorist_confirm motorist_repeat motorist_funds motorist_clock motorist_resume motorist_refused
    motorist_changed)
    add_test(NAME shift.${scenario} COMMAND test_shift "${scenario}")
    string(APPEND quick_index "shift\t$<TARGET_FILE:test_shift>\t${scenario}\n")
    set_tests_properties(shift.${scenario} PROPERTIES LABELS "atomic;wave0;shift" TIMEOUT 5)
endforeach()
add_custom_target(quick_shift_data DEPENDS test_shift reht2_delivery reht2_trip reht2_view)

add_executable(test_journey journey.cpp)
target_link_libraries(test_journey PRIVATE reht2_formats reht2_assets reht2_session reht2_sim reht2_directory reht2_presentation reht2_memory)
foreach(scenario IN ITEMS
    axis_dead axis_clip axis_half axis_range axis_centre axis_reverse
    axis_limit bad_dead bad_centre gas_only brake_only both_pedals
    pedal_calibration one_axis_gas one_axis_brake one_axis_idle turn_limit pad_reverse
    direction unplug replug focus priority pause
    unpause pause_focus pause_key reset confirm decline
    reset_pause reset_twice park_toggle park_release park_hold park_moving
    auto_centre auto_fast coast_neutral coast_gear look_left look_right
    look_return look_both look_slow look_focus orbit_limit zoom_min
    zoom_max orbit_invalid orbit_reset rear_view orbit_cab boom
    upper behind horizon follow parking_lamp pause_banner
    confirm_banner hz30 hz60 jitter backlog hz144
    coast_engine terminal overrun park_slope no_traction late_gate
    just_before exact_gate too_late other_level distant restart_paid restart_crash
    lane_right lane_reverse lane_width lane_join lane_centre lane_ramp lane_end lane_single
    clear_pad shift_pad pad_price pad_edge pad_address
    pad_room pad_floor pad_stop pad_side pad_narrow
    start_zero last_point spacing rooms length north
    altitude bend no_dock no_leg no_mark no_room
    open_leg overlap invalid_mark bad_origin oversize short
    nan_point wrong_x wrong_y wrong_yaw wrong_z wrong_slot
    wrong_mass rolling wrong_room empty wet_nan wet_low
    wet_high bad_gas bad_brake bad_selector hard_left hard_right
    hitch gear_action out_of_sync no_grid idle early_drop
    accept loaded_mass prevent_jump duplicate_load one_integrator cancel
    loss freeze no_drift horn left right
    straight off_line reverse braking brakes coast
    fuel wear distance gear previous one_clock
    supports odometer pedal_range timeout last_tick portal
    last_cell window window_mismatch wall dent blocked
    damage no_repeat reprice competitor rival_wins runner_up
    rival_income reward_gap arrive receipt balance once
    intact place gate account settled pilot
    four six eight wet damp dry
    rig_slot rig_mass rig_twice rig_late rig_short material
    wheel_load roll portrait bonnet offered paid
    failed last_minute still_early blink_off zero_time long_time
    low reserve dry_tank broken negative large
    zero_cash zero_progress full many clock profit
    quarter rank unlit hide body spin
    lights day invalid_lamps base outside steer
    actor_depth)
    add_test(NAME journey.${scenario} COMMAND test_journey "${scenario}")
    string(APPEND quick_index "journey\t$<TARGET_FILE:test_journey>\t${scenario}\n")
    set_tests_properties(journey.${scenario} PROPERTIES LABELS "atomic;wave0;journey" TIMEOUT 5)
endforeach()
add_custom_target(quick_journey_data DEPENDS test_journey reht2_delivery reht2_trip reht2_view)

add_executable(test_roam roam.cpp)
target_link_libraries(test_roam PRIVATE reht2_formats reht2_assets reht2_session reht2_sim reht2_directory reht2_presentation reht2_memory)

foreach(scenario IN ITEMS
    exit_forward exit_reverse exit_touch exit_start exit_along exit_still
    exit_near exit_low exit_high exit_bottom exit_top exit_climb
    exit_skip exit_left exit_right exit_tip exit_oblique exit_empty
    exit_short exit_faster exit_first exit_later exit_peer exit_deck
    exit_rotate ground_slope ground_tip ground_edge ground_hole ground_behind
    ground_rise ground_steep ground_fall ground_void ground_id ground_plane
    ground_layers ground_lower ground_empty ground_missing ground_invalid ground_line
    ground_winding ground_peer ground_prefer ground_guide ground_adjacent ground_remote
    ground_island wall_soft wall_light wall_medium wall_strong wall_heavy
    wall_backing wall_locked wall_add wall_limit wall_max wall_below
    wall_above wall_lower wall_upper wall_sweep wall_clear wall_cross
    wall_peer trail_direct trail_return trail_island trail_gap trail_absent
    trail_unknown trail_empty trail_point trail_small trail_big trail_closed
    trail_hidden trail_tunnel trail_wrong trail_right trail_oneway trail_ramp
    trail_block trail_loop trail_spawn trail_choice trail_other trail_parallel
    trail_region steer_empty steer_left steer_right steer_start steer_fast
    steer_stop steer_rolling steer_far steer_limit steer_restart steer_back
    chart_empty chart_off chart_local chart_filter chart_world chart_edge
    chart_target chart_arrow chart_pose chart_aspect chart_unlit chart_depth chart_mesh
    trip_climb trip_descend trip_bank trip_reverse trip_fall trip_stale
    trip_empty trip_swap trip_solid trip_void trip_block trip_motion
    steer_joint steer_curve steer_cross load_short load_prefix load_path load_dot load_long
    load_quality load_level load_shallow load_deep load_event load_missing
    look_floor look_max look_keys look_repair lane_empty lane_before
    lane_after lane_height lane_bend lane_offset lane_cubic lane_poly
    lane_still dent_fl dent_fc dent_fr dent_l dent_r
    dent_bl dent_bc dent_br spin_fl spin_fc spin_fr
    spin_l spin_r spin_bl spin_bc spin_br switch_0
    switch_1 switch_2 switch_3 switch_4 switch_5 switch_6
    switch_7 switch_8 switch_9 switch_10 switch_11 switch_12
    switch_13 switch_14 switch_15 switch_16 switch_17 switch_18)
    add_test(NAME roam.${scenario} COMMAND test_roam "${scenario}")
    string(APPEND quick_index "roam\t$<TARGET_FILE:test_roam>\t${scenario}\n")
    set_tests_properties(roam.${scenario} PROPERTIES LABELS "atomic;wave0;roam" TIMEOUT 5)
endforeach()
add_custom_target(quick_roam_data DEPENDS test_roam reht2_delivery reht2_trip reht2_view)

add_executable(test_atlas atlas.cpp)
target_link_libraries(test_atlas PRIVATE reht2_formats reht2_assets reht2_directory reht2_presentation reht2_memory)

foreach(scenario IN ITEMS
        key.map key.fleet key.cab key.common key.net key.mtb
        key.mtr key.empty key.escape key.dot key.slash key.wide
        key.zone key.drive key.uppercase key.suffix key.short files.load
        files.key files.quality files.menu files.truck files.absent files.overlay
        files.cab files.missing files.wrong files.indexed files.fallback overlay.valid
        overlay.case overlay.separator overlay.trim overlay.forward overlay.sound overlay.mask
        overlay.palette overlay.background overlay.empty overlay.nul overlay.long overlay.eof
        overlay.nested overlay.unknown overlay.cluster overlay.duplicate overlay.dangling overlay.bare
        overlay.pending overlay.group texture.rgb555 texture.rgb565 texture.duv texture.du
        texture.dv texture.lum texture.short texture.key texture.tile texture.clamp
        texture.color texture.mismatch texture.missing texture.zero texture.unsupported texture.bounds
        texture.cache texture.miss texture.small texture.reset wire.pool wire.instance
        wire.strip wire.uvs wire.normal wire.packed wire.bump wire.indices
        wire.material wire.nan wire.extreme wire.false_nan wire.partial wire.strict
        wire.bad_position wire.flags wire.end wire.truncation tree.counts tree.duplicate
        tree.reuse tree.empty tree.missing tree.rooms tree.cycle tree.self
        tree.unknown tree.shared tree.shadow tree.namespace tree.transform tree.world
        tree.origin tree.invalid tree.level tree.damage tree.distance tree.nan
        tree.eye switch.near switch.far switch.edge switch.eye switch.center
        switch.disabled switch.low switch.medium switch.high switch.tex switch.dark
        switch.damage switch.clip switch.night switch.head switch.size switch.bright
        switch.default switch.group switch.brake switch.reverse switch.tail mount.wheel0
        mount.wheel1 mount.wheel2 mount.wheel3 mount.wheel4 mount.wheel5 mount.wheel6
        mount.wheel7 mount.wheel8 mount.wheelx mount.rule mount.speed mount.tacho
        mount.fuelarrow mount.w0 mount.w1 mount.w2 mount.w3 drive.chase
        drive.cab drive.hidden drive.wheels drive.steer drive.rear drive.spin
        drive.column drive.speed drive.rpm drive.blade drive.clean drive.stationary
        drive.half drive.size drive.shadow drive.sky lights.off lights.brake
        lights.reverse lights.both lights.running lights.stop lights.tail lights.all)
    add_test(NAME atlas.${scenario} COMMAND test_atlas "${scenario}")
    string(APPEND quick_index "atlas\t$<TARGET_FILE:test_atlas>\t${scenario}\n")
    set_tests_properties(atlas.${scenario} PROPERTIES LABELS "atomic;wave0;atlas" TIMEOUT 5)
endforeach()
add_custom_target(quick_atlas_data DEPENDS test_atlas reht2_delivery reht2_trip reht2_view)

add_executable(test_weather weather.cpp ../apps/weather.cpp)
target_include_directories(test_weather PRIVATE ../apps)
target_link_libraries(test_weather PRIVATE reht2_session reht2_sim reht2_formats reht2_assets
    reht2_directory reht2_presentation reht2_memory)
foreach(scenario IN ITEMS
        config.first config.nul config.empty config.long config.size config.outside
        config.bracket config.header config.key config.equals config.sections config.fields
        files.missing files.absent files.no_options files.defaults files.palette files.channel
        files.short files.extra files.switch files.fog files.plane files.finite
        files.start files.period files.days files.fair files.partial calendar.short
        calendar.long calendar.normal calendar.hour calendar.before calendar.dates calendar.night
        calendar.dawn calendar.sunset calendar.day calendar.noon calendar.clear calendar.bad
        calendar.mix calendar.zone calendar.fog calendar.plane calendar.limit calendar.clock
        calendar.midnight calendar.wave calendar.rate storm.wind storm.drift storm.soak
        storm.puddle storm.dry storm.residual storm.fast storm.finite storm.screen
        storm.flash storm.automatic storm.clear storm.roof storm.far storm.near
        storm.busy storm.echo storm.delay storm.once storm.last tunnel.invalid
        tunnel.same tunnel.start tunnel.fade tunnel.edge tunnel.off tunnel.cover
        tunnel.lamps tunnel.return tunnel.auto controls.unknown controls.payload controls.days
        controls.fair controls.low controls.toggle controls.high controls.dip controls.off
        controls.edge controls.dry controls.clean controls.apex controls.sound controls.return
        controls.park controls.idle wet.less wet.more wet.nan wet.dry
        wet.full wet.forced wet.missing wet.custom wet.clay wet.paving
        wet.worn wet.road wet.soil wet.half persist.size persist.short
        persist.flip persist.long persist.key persist.edition persist.equal persist.phase
        persist.future persist.clock persist.period persist.zone persist.previous persist.transition
        persist.blade persist.delay persist.flash persist.lights persist.wet persist.glass
        persist.date audio.pad audio.extra audio.empty audio.silent audio.gust
        audio.roof audio.echo audio.once audio.swipe audio.in audio.limit
        audio.rain audio.cabin audio.duplicate scene.sky scene.tunnel scene.normal
        scene.high scene.stop scene.reverse scene.tail scene.cabin scene.panel
        scene.damp scene.flash scene.fog delivery.disabled delivery.repeat delivery.idle
        delivery.clock delivery.load delivery.midnight delivery.deadline delivery.finished delivery.lamps
        delivery.command delivery.replay cli.implicit cli.zero cli.day cli.zone
        cli.fair cli.hour cli.tick cli.out_of_order cli.malformed cli.unknown
        cli.duplicate cli.missing cli.same_tick)
    add_test(NAME weather.${scenario} COMMAND test_weather "${scenario}")
    string(APPEND quick_index "weather\t$<TARGET_FILE:test_weather>\t${scenario}\n")
    set_tests_properties(weather.${scenario} PROPERTIES LABELS "atomic;wave0;weather" TIMEOUT 5)
endforeach()
add_custom_target(quick_weather_data DEPENDS test_weather reht2_delivery reht2_trip)

add_executable(test_commerce commerce.cpp)
target_link_libraries(test_commerce PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
        value.new value.used value.stolen value.both value.odd value.zero
        value.police value.wrong value.bad value.wear value.tyres value.brakes
        value.dual value.empty value.no_price value.engine value.round value.full_kit
        value.kit_damage value.change value.invalid stock.low stock.high stock.below
        stock.boundary stock.after stock.near stock.other stock.far stock.width
        stock.bands stock.dealer stock.used stock.buyer stock.coach stock.colours
        stock.slice stock.stale stock.farthest stock.tie stock.disabled stock.taken
        stock.sold stock.owner stock.forged stock.channel stock.missing stock.permute
        radio.outside radio.edge radio.dealer radio.mafia radio.wrong radio.revision
        radio.leave radio.empty radio.self radio.moving radio.cancel radio.gone
        radio.booked order.preview order.decline order.poor order.exact order.wrong
        order.unlisted order.reserve order.double order.wrong_site order.direct order.near
        order.outside order.bought order.once order.debit order.retry order.scarce
        order.cheap order.rich order.refresh order.no_space order.ordinary order.check
        order.clock mafia.reject mafia.roll mafia.advance mafia.funds mafia.decline
        mafia.delivery mafia.flags mafia.base mafia.sale mafia.clear mafia.patrol
        mafia.other save.v3 save.header save.pending save.title save.combined
        save.nesting save.ticket save.owner save.no_ticket save.future save.node
        save.issue save.count save.mismatch save.expiry save.checksum save.repeat
        save.ready career.cancel career.confirm career.total career.no_order career.debt
        career.elsewhere career.switch career.staff career.back career.save career.swap_wait
        counter.base counter.alone counter.hire counter.old counter.stolen counter.dealer
        counter.collect counter.pump counter.workshop counter.leave counter.end)
    add_test(NAME commerce.${scenario} COMMAND test_commerce "${scenario}")
    string(APPEND quick_index "commerce\t$<TARGET_FILE:test_commerce>\t${scenario}\n")
    set_tests_properties(commerce.${scenario} PROPERTIES LABELS "atomic;wave0;commerce" TIMEOUT 5)
endforeach()
add_custom_target(quick_commerce_data DEPENDS test_commerce reht2_delivery)

add_executable(test_law law.cpp)
target_link_libraries(test_law PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
        fault.wrong fault.wrong_edge fault.wrong_yard fault.back fault.back_slow fault.back_slip
        fault.park fault.park_yard fault.park_hit fault.solid fault.solid_edge fault.dashes
        fault.merge fault.ahead fault.rear fault.invalid fault.bits fault.soft
        fault.heavy fault.nan fault.radius fault.height fault.outside book.empty
        book.innocent book.blind book.police book.minimum book.fraction book.invalid
        book.clock book.pending book.older book.boundary book.expire book.later
        book.accident book.repeat book.priority book.reset book.series book.partial
        book.debit book.once book.new light.bare light.green light.invalid
        light.phases light.enter light.replace light.unseen light.bad_exit light.exit
        light.double light.again patrol.rear patrol.soft patrol.far patrol.stopped
        patrol.civil patrol.expired patrol.miss patrol.edge patrol.back patrol.opposite
        patrol.police patrol.run patrol.timeout patrol.manual patrol.stop patrol.red
        patrol.other patrol.wait pay.line pay.alone pay.far pay.green
        pay.entry pay.event pay.balance pay.hud pay.isolated pay.once
        queue.rival queue.last queue.invalid queue.stale queue.height queue.parallel
        queue.first queue.two queue.tie queue.all queue.time queue.delta
        queue.mass queue.peak queue.pair queue.gap queue.new queue.hold
        meet.driver meet.retreat meet.odometer meet.private meet.stream meet.police
        meet.release meet.wall meet.lane meet.bridge meet.blame meet.innocent
        company.clock company.unhurt company.both company.seat company.distance company.correct
        company.replay company.cancel company.next follow.solo follow.opposite follow.bridge
        follow.behind follow.offset follow.brake follow.staff pay.pending pay.receipt)
    add_test(NAME law.${scenario} COMMAND test_law "${scenario}")
    string(APPEND quick_index "law\t$<TARGET_FILE:test_law>\t${scenario}\n")
    set_tests_properties(law.${scenario} PROPERTIES LABELS "atomic;wave0;law" TIMEOUT 5)
endforeach()
add_custom_target(quick_law_data DEPENDS test_law reht2_delivery)



add_executable(test_economy economy.cpp)
target_link_libraries(test_economy PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
    debt_zero debt_healthy debt_high debt_time debt_tickmax debt_start
    debt_low debt_same debt_second debt_covered debt_early debt_deadline
    debt_equal debt_over debt_short debt_repeat debt_sweep debt_load
    debt_late debt_post debt_nohire debt_noevent debt_elapsed debt_frozen
    debt_nosale wage_idle wage_fraction wage_split wage_early wage_exact
    wage_rise wage_fall wage_mixed wage_many wage_fixed wage_noquote
    wage_bad wage_limit wage_full wage_lacking wage_huge wage_refund
    wage_operate wage_empty wage_debt wage_twice wage_solvency wage_absent
    wage_quote cost_zero cost_stopped cost_owner cost_private cost_distance
    cost_bad cost_nan cost_huge cost_fraction cost_infinity ai_fleet
    ai_limit ai_full ai_half ai_reopen ai_bad_time ai_idle
    ai_bad_id ai_bad_prize ai_bad_clock ai_bad_road ai_overflow ai_drive
    ai_loss ai_grants ai_reset ai_growth ai_expire ai_prize
    ai_rich ai_tie ai_broke ai_working ai_parked ai_staff
    ai_threshold ai_logo ai_choice ai_both ai_owner ai_pay
    ai_standings ai_busy ai_one ai_shortage ai_replay run_income
    run_chase run_start run_held run_share run_refund run_insolvent
    run_invalid run_balance run_credit run_workload run_clock run_rate
    run_cost rhc_size rhc_short rhc_loop rhc_end rhc_checks
    rhc_credit rhc_world rhc_clock rhc_limit rhc_range rhc_id
    rhc_car rhc_owner rhc_absent rhc_logo rhc_zero rhc_reserved
    rhc_used rhc_wins rhc_grants rhc_debt rhc_expired rhc_future
    rhc_worker rhc_prepaid rhc_crc)
    add_test(NAME economy.${scenario} COMMAND test_economy "${scenario}")
    string(APPEND quick_index "economy\t$<TARGET_FILE:test_economy>\t${scenario}\n")
    set_tests_properties(economy.${scenario} PROPERTIES LABELS "atomic;wave0;economy" TIMEOUT 5)
endforeach()
add_custom_target(quick_economy_data DEPENDS test_economy reht2_delivery)

add_executable(test_firm firm.cpp)
target_link_libraries(test_firm PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
    pay_return pay_license pay_cancel pay_wrong pay_again pay_hire
    pay_loss pay_short pay_debit pay_empty pay_equipment pay_renew
    pay_end pay_cross pay_pair pay_both pay_overflow pay_underflow
    pay_travel_overflow pay_leave_once rank_equal rank_exact rank_low rank_high
    rank_round rank_enemy rank_swap rank_join rank_price rank_volume
    rank_empty rank_zero rank_tractor rank_same rank_parked rank_reverse
    rank_full rank_fee rank_fee_full rank_fee_zero rank_fee_real rank_bad_fee
    rank_duplicate rank_id rank_variant rank_index rank_orphan rank_cycle
    rank_nested rank_nan rank_negative rank_semi rank_dealer pool_order
    pool_roles pool_large pool_tractor pool_empty pool_fuel pool_player
    pool_last pool_first pool_block pool_other pool_worker pool_available
    pool_park pool_expired pool_sale pool_release pool_twin pool_identity
    pool_human pool_missing pool_fill pool_vacancies pool_staff pool_independent
    save_rival save_market save_trade save_exact save_decline save_last
    save_dismiss save_no_repeat save_growth save_recursive save_zero save_unknown
    save_range save_legacy save_crc)
    add_test(NAME firm.${scenario} COMMAND test_firm "${scenario}")
    string(APPEND quick_index "firm\t$<TARGET_FILE:test_firm>\t${scenario}\n")
    set_tests_properties(firm.${scenario} PROPERTIES LABELS "atomic;wave0;firm" TIMEOUT 5)
endforeach()
add_custom_target(quick_firm_data DEPENDS test_firm reht2_delivery)

add_executable(test_streak streak.cpp)
target_link_libraries(test_streak PRIVATE reht2_session reht2_sim reht2_formats reht2_assets reht2_directory)
foreach(scenario IN ITEMS
    term_draw term_extremes
    zero tiers overflow tanker_pool tractor_pool tanker_grid
    solo_bonus fuel_bonus future rival rival_late third
    eighth seventh second first limit shared_bonus
    same_end late_finish once clock job_break job_empty
    job_fuel job_restart job_state job_receipt job_after job_queue
    job_hud job_cash job_reload job_hire job_limit job_decline
    job_hired_save job_earliest job_expire job_wear job_cancel ring_quit
    ring_wrong ring_prefix ring_restore ring_third ring_next save_fuel
    save_damage save_nested save_legacy save_old_garage save_empty save_large
    save_unknown save_recursive save_repeated save_zero save_wrong_layout save_truncated
    save_tail save_grants save_career grid_same grid_variant grid_unknown
    grid_seed grid_role grid_invalid grid_body grid_power grid_tank
    grid_limit grid_duplicate grid_start grid_radio grid_distinct grid_money)
    add_test(NAME streak.${scenario} COMMAND test_streak "${scenario}")
    string(APPEND quick_index "streak\t$<TARGET_FILE:test_streak>\t${scenario}\n")
    set_tests_properties(streak.${scenario} PROPERTIES LABELS "atomic;wave0;streak" TIMEOUT 5)
endforeach()
add_custom_target(quick_streak_data DEPENDS test_streak reht2_delivery)

add_custom_target(quick_vehicle DEPENDS test_devices test_stations test_patrol test_radar test_hud test_fuel test_transmission test_company test_circuit)


add_executable(test_circuit circuit.cpp)
target_link_libraries(test_circuit PRIVATE reht2_session reht2_sim reht2_formats)
foreach(scenario IN ITEMS
        entry.accept entry.exit entry.late entry.wait entry.side entry.reverse
        invite.range invite.fleet invite.floor invite.cap invite.invalid invite.open invite.close invite.cooldown
        prize.two prize.three prize.seven prize.eight prize.loss career.slot career.empty career.trailer career.early career.binding career.duplicate career.wear career.quit career.reload
        lamp.blink lamp.green lamp.off
        plane.pierce plane.arrive plane.repeat plane.reverse plane.left plane.right plane.oblique plane.bridge plane.parallel
        lap.time lap.order lap.skip lap.repeat lap.cut lap.return lap.two lap.three lap.four lap.rewind lap.withdraw
        ai.radius ai.z ai.order ai.early ai.twice ai.nine
        rank.close rank.lap rank.wrap rank.false rank.withdraw rank.line rank.time rank.subtick rank.equal
        prize.first prize.expiry prize.solo prize.second prize.repeat prize.early prize.overflow
        road.nan road.under road.over road.out road.edge
        scene.invalid
        grid.empty grid.large grid.slot grid.invalid grid.full grid.withdraw grid.block grid.launch grid.turn
        save.early save.track save.roster save.grid save.seed save.tech save.edition save.mid save.truncated save.damaged save.trailing save.cmd save.count save.duration)
    add_test(NAME ring.${scenario} COMMAND test_circuit "${scenario}")
    string(APPEND quick_index "circuit\t$<TARGET_FILE:test_circuit>\t${scenario}\n")
    set_tests_properties(ring.${scenario} PROPERTIES LABELS "atomic;wave0;circuit" TIMEOUT 5)
endforeach()
add_custom_target(quick_ring_data DEPENDS test_circuit reht2_delivery)

add_executable(test_shortcuts shortcuts.cpp)
target_link_libraries(test_shortcuts PRIVATE reht2_session reht2_sim)
foreach(scenario IN ITEMS
    visit.threshold visit.reverse visit.backtrack visit.repeat visit.handover visit.shared visit.exit visit.unbound visit.height visit.diagonal visit.width visit.nan visit.service visit.ordinary visit.deck
    graph.branch graph.junction graph.anchor graph.loop graph.seam graph.bad graph.limit
    path.visible path.hidden path.blocked path.dead path.oneway path.ai path.guide path.cost path.distance path.closed path.illegal path.zero path.far
    save.empty save.partial save.multi save.revealed save.reset save.invalid save.duplicate save.bounds save.edition save.dataset save.corrupt save.truncated save.trailing save.count)
    add_test(NAME map.cut.${scenario} COMMAND test_shortcuts "${scenario}")
    string(APPEND quick_index "shortcuts\t$<TARGET_FILE:test_shortcuts>\t${scenario}\n")
    set_tests_properties(map.cut.${scenario} PROPERTIES LABELS "atomic;wave0;shortcuts;map" TIMEOUT 5)
endforeach()
add_custom_target(quick_cuts_data DEPENDS test_shortcuts reht2_delivery)

add_executable(test_travel travel.cpp)
target_link_libraries(test_travel PRIVATE reht2_assets reht2_presentation)
foreach(scenario IN ITEMS map.invalid map.empty map.scale map.north map.levels map.edge map.filter map.blink
        map.drivers map.unknown text.duplicate text.unsafe text.two text.escape text.empty text.trailing text.truncated
        text.utf8 text.large text.value text.missing text.money pager.empty pager.order pager.pause pager.history
        pager.expiry pager.interrupt pager.overflow pager.mute pager.audio pager.hold pager.bad)
    add_test(NAME map.${scenario} COMMAND test_travel "${scenario}")
    string(APPEND quick_index "travel\t$<TARGET_FILE:test_travel>\t${scenario}\n")
    set_tests_properties(map.${scenario} PROPERTIES LABELS "atomic;wave0;travel;map;pager" TIMEOUT 5)
endforeach()
add_executable(test_rockfall rockfall.cpp)
target_link_libraries(test_rockfall PRIVATE reht2_sim reht2_session reht2_formats)
foreach(scenario IN ITEMS data.quad data.corners data.surface data.material data.params data.large data.nan
        hit.open hit.clear hit.face hit.back hit.other hit.edge hit.vertex hit.skirt hit.away hit.into
        hit.car hit.truck hit.deck hit.lip hit.invalid hit.fast hit.space
        route.store route.reverse route.keep route.lost route.backtrack route.new route.divert route.ambiguous
        route.nan route.empty route.many route.index route.size
        save.repeat save.resume save.future save.cursor save.clock save.tries save.random save.active
        save.size save.magic save.version save.checksum save.map save.layout save.edition)
    add_test(NAME race.traffic.slide.${scenario} COMMAND test_rockfall "${scenario}")
    string(APPEND quick_index "rockfall\t$<TARGET_FILE:test_rockfall>\t${scenario}\n")
    set_tests_properties(race.traffic.slide.${scenario} PROPERTIES LABELS "atomic;wave0;race;traffic;rockfall" TIMEOUT 5)
endforeach()
add_executable(test_roadworks roadworks.cpp)
target_link_libraries(test_roadworks PRIVATE reht2_sim reht2_formats)
foreach(scenario IN ITEMS data.actors data.rail data.count data.nan data.large
        time.period time.radius time.boundary time.once time.defer time.neighbour time.retry
        time.repeat time.bounds hit.water hit.roller hit.permanent hit.hit hit.reverse hit.plant bad.active bad.clock
        bad.roller bad.axis bad.height bad.size bad.wall bad.count bad.empty bad.off lane.right lane.other
        lane.parallel lane.across lane.taper lane.halt lane.median road.split road.idle road.resume road.stop
        road.spawn road.pilot)
    add_test(NAME race.traffic.works.${scenario} COMMAND test_roadworks "${scenario}")
    string(APPEND quick_index "roadworks\t$<TARGET_FILE:test_roadworks>\t${scenario}\n")
    set_tests_properties(race.traffic.works.${scenario} PROPERTIES LABELS "atomic;wave0;race;traffic;roadworks;batch_roadworks" TIMEOUT 5)
endforeach()
add_executable(test_patrol patrol.cpp)
target_link_libraries(test_patrol PRIVATE reht2_session reht2_sim)
foreach(scenario IN ITEMS rule.idle rule.warning rule.other rule.range rule.broken rule.ahead rule.behind
        rule.far rule.target rule.stationary rule.base rule.pace rule.post call.paused call.repeat call.comply
        place.roles place.overlap place.invalid place.large place.late place.return place.seed place.long place.high road.join
        road.arrival road.multiple road.watch road.silent road.far road.speed road.leave road.withdraw road.disabled
        road.stop road.block light.normal light.incident light.other light.cancel light.wake light.pass
        turn.normal turn.occupied turn.priority radio)
    add_test(NAME race.traffic.patrol.${scenario} COMMAND test_patrol "${scenario}")
    string(APPEND quick_index "patrol\t$<TARGET_FILE:test_patrol>\t${scenario}\n")
    set_tests_properties(race.traffic.patrol.${scenario} PROPERTIES LABELS "atomic;wave0;race;traffic;patrol" TIMEOUT 5)
endforeach()
add_executable(test_incident incident.cpp)
target_link_libraries(test_incident PRIVATE reht2_assets reht2_sim reht2_memory)
foreach(scenario IN ITEMS data.static data.count data.plane data.offset data.nan data.parameter
        water.boundary water.lower water.side water.switch water.remove water.remote water.dry
        back.start back.limit back.reset back.signal back.end back.obstacle back.throttle back.brake back.fade
        crash.miss crash.pair crash.soft crash.stop crash.wait crash.resume crash.reverse crash.blocked
        crash.interrupt crash.wall crash.tail crash.bridge crash.leave crash.return crash.removed crash.repeat
        crash.unobserved crash.station crash.reverse_order crash.held crash.observer crash.player crash.paid
        crash.intersection crash.cautious crash.overpass)
    add_test(NAME race.traffic.incident.${scenario} COMMAND test_incident "${scenario}")
    string(APPEND quick_index "incident\t$<TARGET_FILE:test_incident>\t${scenario}\n")
    set_tests_properties(race.traffic.incident.${scenario} PROPERTIES LABELS "atomic;wave0;race;traffic;incident;batch_incident" TIMEOUT 5)
endforeach()
add_executable(test_congestion congestion.cpp)
target_link_libraries(test_congestion PRIVATE reht2_sim)
foreach(scenario IN ITEMS pair no_self speed slow radius height disjoint dense virtual clear stand released expired traffic
        lane.brake lane.return lane.bridge lane.wide lane.parallel lane.committed lane.same
        block.cab block.rear block.short block.bridge block.behind block.resume
        queue.overlap queue.invalid queue.short queue.cadence queue.hold queue.suppress queue.both
        queue.solid queue.wall queue.opposing queue.signal queue.reclose queue.withdraw queue.bypass)
    add_test(NAME race.traffic.jam.${scenario} COMMAND test_congestion "${scenario}")
    string(APPEND quick_index "congestion\t$<TARGET_FILE:test_congestion>\t${scenario}\n")
    set_tests_properties(race.traffic.jam.${scenario} PROPERTIES LABELS "atomic;wave0;race;traffic;jam;batch_congestion" TIMEOUT 5)
endforeach()
add_executable(test_departure departure.cpp)
target_link_libraries(test_departure PRIVATE reht2_session reht2_assets reht2_sim)
foreach(scenario IN ITEMS flags forward reverse closed disconnected wrong_site no_store sale clock late overflow
        capacity expiry wait launch finish stationary tail crossing bridge parallel wall side release collision
        near hysteresis traffic radio stale hired)
    add_test(NAME race.traffic.parking.${scenario} COMMAND test_departure "${scenario}")
    string(APPEND quick_index "departure\t$<TARGET_FILE:test_departure>\t${scenario}\n")
    set_tests_properties(race.traffic.parking.${scenario} PROPERTIES LABELS "atomic;wave0;race;traffic;parking;batch_departure" TIMEOUT 5)
endforeach()
add_executable(test_signals signals.cpp)
target_link_libraries(test_signals PRIVATE reht2_assets reht2_sim reht2_memory)
foreach(scenario IN ITEMS data.map data.offset data.code data.channel data.partial data.count data.duplicate
        data.opposite data.unit data.nan time.cycle time.flash time.yellow time.exit time.wrap
        time.anticipate line heading bounds room queue manual stop)
    add_test(NAME race.traffic.signal.${scenario} COMMAND test_signals "${scenario}")
    string(APPEND quick_index "signals\t$<TARGET_FILE:test_signals>\t${scenario}\n")
    set_tests_properties(race.traffic.signal.${scenario} PROPERTIES LABELS "atomic;wave0;race;traffic;signals;batch_signals" TIMEOUT 5)
endforeach()
add_executable(test_traffic_path traffic_path.cpp)
target_link_libraries(test_traffic_path PRIVATE reht2_assets reht2_sim)
foreach(scenario IN ITEMS select fork reverse direction closure weight cycle bad extend uturn headway
        curve refresh near bridge score seam curve3d brake binding cross flyover straight expiry priority levels time commit release through shallow hairpin unstuck
        signal.stop signal.green signal.bypass signal.preview signal.spawn
        entry.standing entry.tail entry.across entry.merge entry.adjacent entry.behind entry.early entry.bridge
        merge.parallel merge.shallow merge.first merge.tail merge.queue merge.release
        zone.junction zone.solid zone.narrow zone.yard zone.wall zone.bridge zone.bend zone.crest zone.end
        pass.clear pass.bridge pass.solid pass.opposite pass.rear pass.reserved pass.equal pass.wait pass.abort
        pass.gone pass.withdraw pass.stopped)
    add_test(NAME race.traffic.map.${scenario} COMMAND test_traffic_path "${scenario}")
    string(APPEND quick_index "traffic_path\t$<TARGET_FILE:test_traffic_path>\t${scenario}\n")
    set_tests_properties(race.traffic.map.${scenario} PROPERTIES LABELS "atomic;wave0;race;traffic;batch_traffic_path" TIMEOUT 5)
endforeach()
add_executable(test_traffic traffic.cpp)
target_link_libraries(test_traffic PRIVATE reht2_session reht2_sim)
foreach(scenario IN ITEMS roles invalid tractor empty blocked oneway narrow capacity spacing reuse age repeat
        sight.heading sight.level sight.lane sight.range path.curve path.reverse path.rooms path.collision path.touch
        path.wall path.constraint path.clear path.brake path.restart trip.control trip.peers trip.paid)
    add_test(NAME race.traffic.${scenario} COMMAND test_traffic "${scenario}")
    string(APPEND quick_index "traffic\t$<TARGET_FILE:test_traffic>\t${scenario}\n")
    set_tests_properties(race.traffic.${scenario} PROPERTIES LABELS "atomic;wave0;race;traffic;batch_traffic" TIMEOUT 5)
endforeach()
add_executable(test_rival_motion rival_motion.cpp)
target_link_libraries(test_rival_motion PRIVATE reht2_session reht2_sim)
foreach(scenario IN ITEMS mode.range mode.hold mode.stopped mode.wrap mode.resume turn.left turn.right turn.stationary
        straight height curve slope wall handoff fast slow odometer departure cycling)
    add_test(NAME race.motion.${scenario} COMMAND test_rival_motion "${scenario}")
    string(APPEND quick_index "rival_motion\t$<TARGET_FILE:test_rival_motion>\t${scenario}\n")
    set_tests_properties(race.motion.${scenario} PROPERTIES LABELS "atomic;wave0;race;motion;batch_rival_motion" TIMEOUT 5)
endforeach()
add_executable(test_company company.cpp)
# Give multi-config generators a single build graph for the selected batch.
add_custom_target(quick_map DEPENDS test_company test_travel)
add_custom_target(quick_travel DEPENDS quick_map test_rockfall)
add_custom_target(quick_map_data DEPENDS quick_map reht2_delivery)
add_custom_target(quick_slide_data DEPENDS test_rockfall reht2_delivery)
add_custom_target(quick_travel_data DEPENDS quick_travel reht2_delivery)
add_test(NAME company.flow.map COMMAND test_company flow.map)
set_tests_properties(company.flow.map PROPERTIES LABELS "atomic;company;map;travel" TIMEOUT 5)
target_link_libraries(test_company PRIVATE reht2_session reht2_sim reht2_assets)
string(APPEND quick_index "travel\t$<TARGET_FILE:test_company>\tflow.map\n")
string(APPEND quick_index "company\t$<TARGET_FILE:test_company>\tflow.map\n")
foreach(scenario IN ITEMS table.var table.truncated table.links table.fields
        hire.identity hire.qualification hire.deadline hire.funds hire.load hire.overflow hire.logos hire.dismiss
        save.licence save.continue save.contract save.inputs save.truncated save.fields save.signed
        work.odometer work.renew work.leave work.split work.debt work.two flow.haul flow.reject flow.garage flow.market)
    add_test(NAME company.${scenario} COMMAND test_company "${scenario}")
    string(APPEND quick_index "company\t$<TARGET_FILE:test_company>\t${scenario}\n")
    set_tests_properties(company.${scenario} PROPERTIES LABELS "atomic;company" TIMEOUT 5)
endforeach()
add_executable(test_dealer dealer.cpp)
target_link_libraries(test_dealer PRIVATE reht2_session reht2_sim reht2_assets)
foreach(scenario IN ITEMS table.rows table.syntax table.limits table.ambiguous
        shop.empty shop.model shop.paint price refund equal overflow reject reserve collect poor stock snapshot tamper)
    add_test(NAME dealer.${scenario} COMMAND test_dealer "${scenario}")
    string(APPEND quick_index "dealer\t$<TARGET_FILE:test_dealer>\t${scenario}\n")
    set_tests_properties(dealer.${scenario} PROPERTIES LABELS "atomic;dealer;batch_dealer" TIMEOUT 5)
endforeach()
add_executable(test_market market.cpp)
target_link_libraries(test_market PRIVATE reht2_session reht2_sim reht2_assets)
foreach(scenario IN ITEMS node new.seed new.balance new.full new.invalid visit.focus visit.deadline
        visit.remove visit.period visit.distance visit.reload mixed buy bytes)
    add_test(NAME market.${scenario} COMMAND test_market "${scenario}")
    string(APPEND quick_index "market\t$<TARGET_FILE:test_market>\t${scenario}\n")
    set_tests_properties(market.${scenario} PROPERTIES LABELS "atomic;market;wave0;batch_market" TIMEOUT 5)
endforeach()
add_executable(test_radio radio.cpp)
target_link_libraries(test_radio PRIVATE reht2_session reht2_sim)
foreach(scenario IN ITEMS silent invalid range sphere tie cycle empty talk.race talk.lock talk.close
        talk.role talk.revision talk.replace talk.leave dealer.expiry dealer.absent dealer.pay dealer.cancel dealer.gone)
    add_test(NAME radio.${scenario} COMMAND test_radio "${scenario}")
    string(APPEND quick_index "radio\t$<TARGET_FILE:test_radio>\t${scenario}\n")
    set_tests_properties(radio.${scenario} PROPERTIES LABELS "atomic;radio;wave0;batch_radio" TIMEOUT 5)
endforeach()
add_executable(test_hud hud.cpp)
target_link_libraries(test_hud PRIVATE reht2_session reht2_sim reht2_presentation)
foreach(scenario IN ITEMS read.speed read.mph read.rpm read.gear read.idle read.clutch read.finance read.f3 read.time read.bars read.limits
        road.skin road.invalid road.strip road.wide road.speed road.time road.fuel road.offer road.staff road.info road.resize road.names
        permit.first permit.same permit.large empty first carry finish rank rival volume mass loss expiry cancel drive)
    add_test(NAME hud.${scenario} COMMAND test_hud "${scenario}")
    string(APPEND quick_index "hud\t$<TARGET_FILE:test_hud>\t${scenario}\n")
    set_tests_properties(hud.${scenario} PROPERTIES LABELS "atomic;hud;wave0" TIMEOUT 5)
endforeach()
add_executable(test_radar radar.cpp)
target_link_libraries(test_radar PRIVATE reht2_assets reht2_session reht2_sim reht2_memory)
foreach(scenario IN ITEMS data.map data.count data.id data.orientation data.nan data.extent
        invalid thresholds direction scope warning expiry ledger cancel)
    add_test(NAME radar.${scenario} COMMAND test_radar "${scenario}")
    string(APPEND quick_index "radar\t$<TARGET_FILE:test_radar>\t${scenario}\n")
    set_tests_properties(radar.${scenario} PROPERTIES LABELS "atomic;radar;wave0" TIMEOUT 5)
endforeach()
add_executable(test_transmission transmission.cpp)
target_link_libraries(test_transmission PRIVATE reht2_session reht2_sim)
foreach(scenario IN ITEMS thresholds hysteresis skip tachometer peak slope braking reverse drag engine
        load clock invalid pedals)
    add_test(NAME transmission.${scenario} COMMAND test_transmission "${scenario}")
    string(APPEND quick_index "fuel\t$<TARGET_FILE:test_transmission>\t${scenario}\n")
    set_tests_properties(transmission.${scenario} PROPERTIES LABELS "atomic;fuel;transmission;wave0" TIMEOUT 5)
endforeach()
add_executable(test_fuel fuel.cpp)
foreach(scenario IN ITEMS envelope entry queue resume legacy late)
    add_test(NAME race.yard.${scenario} COMMAND test_fuel "yard_${scenario}")
    string(APPEND quick_index "fuel\t$<TARGET_FILE:test_fuel>\tyard_${scenario}\n")
    set_tests_properties(race.yard.${scenario} PROPERTIES LABELS "atomic;wave0;race;fuel" TIMEOUT 5)
endforeach()
target_link_libraries(test_fuel PRIVATE reht2_session reht2_sim reht2_presentation)
foreach(scenario IN ITEMS no_service ledger moving full short equal surplus refuse back off lost drop emergency)
    add_test(NAME radio.help.${scenario} COMMAND test_fuel "help_${scenario}")
    string(APPEND quick_index "fuel\t$<TARGET_FILE:test_fuel>\thelp_${scenario}\n")
    set_tests_properties(radio.help.${scenario} PROPERTIES LABELS "atomic;wave0;radio;fuel" TIMEOUT 5)
endforeach()
foreach(scenario IN ITEMS spec invalid load idle empty economy tank tyre reverse heat ventilation pads pressure
        gauge warning quote tariff damage equal insufficient surplus high restore phase
        dry stall coast brake tow blocked duplicate ledger cancel expire
        save_condition save_bounds save_mismatch save_receipt save_carry save_market save_booking save_trade save_corrupt)
    add_test(NAME fuel.${scenario} COMMAND test_fuel "${scenario}")
    string(APPEND quick_index "fuel\t$<TARGET_FILE:test_fuel>\t${scenario}\n")
    set_tests_properties(fuel.${scenario} PROPERTIES LABELS "atomic;fuel;wave0" TIMEOUT 5)
endforeach()
add_custom_target(quick_power DEPENDS test_fuel test_transmission)
add_executable(test_navigation navigation.cpp)
target_link_libraries(test_navigation PRIVATE reht2_assets reht2_session reht2_sim)
foreach(scenario IN ITEMS lane reverse weight bridge isolated curve closure range direct unknown binding ledger divided index large order gap field group shoulder acquire broken turn weighted mixed separate expired merge arrival divider loop)
    add_test(NAME navigation.${scenario} COMMAND test_navigation "${scenario}")
    string(APPEND quick_index "navigation\t$<TARGET_FILE:test_navigation>\t${scenario}\n")
    set_tests_properties(navigation.${scenario} PROPERTIES LABELS "atomic;wave0;navigation;batch_navigation" TIMEOUT 5)
endforeach()
add_custom_target(quick_orders DEPENDS test_manifest test_depots test_freight test_steering test_warehouse)
add_custom_target(quick_career DEPENDS test_competition test_crossing test_tail test_relay test_population test_access test_roadside test_pursuit test_handover test_field test_continuity test_dispatch test_commerce test_intervention test_law test_encounter test_swap test_haulage test_economy quick_orders test_race test_rival_motion test_streak test_firm
    test_company test_dealer test_market test_hud test_circuit)
add_custom_target(quick_roads DEPENDS test_traffic test_traffic_path test_signals test_departure
    test_congestion test_incident test_roadworks test_rockfall test_patrol)
add_custom_target(quick_atomic DEPENDS test_competition test_onboard test_crossing test_tail test_relay test_population test_display test_sport test_video test_access test_roadside test_pursuit test_soundscape test_menu test_lamps test_handover test_field test_continuity test_dispatch test_shift test_journey test_roam test_atlas test_weather test_commerce test_intervention test_law test_encounter test_swap test_haulage test_economy test_firm test_streak test_oil test_hitch quick_orders quick_roads quick_vehicle test_wheels test_shortcuts
    test_travel test_navigation test_rival_motion test_race test_dealer test_market test_radio)
add_custom_target(quick_atomic_data DEPENDS quick_atomic reht2_sport reht2_delivery reht2_trip reht2_view)
if(NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR)
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/quick-$<CONFIG>.tsv" CONTENT "${quick_index}")
    if(CMAKE_CROSSCOMPILING)
        string(REPLACE ";" "\n" quick_emulator "${CMAKE_CROSSCOMPILING_EMULATOR}")
        file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/quick-$<CONFIG>.runner" CONTENT "${quick_emulator}\n")
    endif()
endif()
add_executable(test_delivery delivery.cpp)
target_link_libraries(test_delivery PRIVATE reht2_session reht2_sim reht2_assets)
foreach(scenario IN ITEMS routes receipt rejection traffic saves waybill)
    add_test(NAME delivery.${scenario} COMMAND test_delivery "${scenario}")
endforeach()
add_test(NAME delivery.cli COMMAND "${CMAKE_COMMAND}"
    "-DFIXTURE=$<TARGET_FILE:test_delivery>" "-DPROGRAM=$<TARGET_FILE:reht2_delivery>"
    "-DRUNNER=${CMAKE_CROSSCOMPILING_EMULATOR}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckDelivery.cmake")
add_executable(test_trip trip.cpp)
target_link_libraries(test_trip PRIVATE reht2_session reht2_sim)
foreach(scenario IN ITEMS flat turn slope gap wall seam controls)
    add_test(NAME trip.${scenario} COMMAND test_trip "${scenario}")
endforeach()
if(REHT2_GLES2)
    add_test(NAME view.gles2 COMMAND reht2_view --self-test)
    set_tests_properties(view.gles2 PROPERTIES TIMEOUT 90 LABELS graphics)
endif()

add_executable(test_drive drive.cpp)
target_link_libraries(test_drive PRIVATE reht2_session reht2_sim)
foreach(scenario IN ITEMS acceleration coasting braking reverse thresholds validation keys)
    add_test(NAME drive.${scenario} COMMAND test_drive "${scenario}")
endforeach()

reht2_test(drive_replay reht2_session)
set_tests_properties(drive_replay PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_executable(test_directory directory.cpp)
target_link_libraries(test_directory PRIVATE reht2_directory)
add_test(NAME inspect.cli COMMAND "${CMAKE_COMMAND}"
    "-DFIXTURE=$<TARGET_FILE:test_directory>" "-DPROGRAM=$<TARGET_FILE:reht2_inspect>"
    "-DRUNNER=${CMAKE_CROSSCOMPILING_EMULATOR}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckInspect.cmake")

add_test(NAME drive.cli COMMAND "${CMAKE_COMMAND}"
    "-DFIXTURE=$<TARGET_FILE:test_directory>" "-DPROGRAM=$<TARGET_FILE:reht2_replay>"
    "-DPLAN=${PROJECT_SOURCE_DIR}/examples/flat.drive"
    "-DRUNNER=${CMAKE_CROSSCOMPILING_EMULATOR}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckDrive.cmake")

function(replay_case name status text)
    add_test(NAME replay.${name} COMMAND "${CMAKE_COMMAND}"
        "-DPROGRAM=$<TARGET_FILE:reht2_replay>"
        "-DRUNNER=${CMAKE_CROSSCOMPILING_EMULATOR}" "-DARGS=${ARGN}"
        "-DSTATUS=${status}" "-DEXPECTED=${text}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckReplay.cmake")
endfunction()

replay_case(default 0 "ticks=8 held=4 presses=2 down=0 rng=2388811721")
replay_case(custom 0 "ticks=4 held=2 presses=1 down=0 rng=955863294" --input 0110 --seed 42)
replay_case(max_seed 0 "ticks=1 held=1 presses=1 down=1 rng=1012239698" --seed 4294967295 --input 1)
replay_case(invalid 2 "Invalid button at tick 2" --input 10x1)
replay_case(overflow 2 "Invalid unsigned 32-bit seed" --seed 4294967296)

add_test(NAME core.boundaries COMMAND "${CMAKE_COMMAND}" -P "${PROJECT_SOURCE_DIR}/cmake/CheckCore.cmake")

option(REHT2_TEST_INSTALLATIONS "Check local P0 game data in HT2_GOG and HT2_STEAM" OFF)
if(REHT2_TEST_INSTALLATIONS)
    find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
    # Python runs on the host. Apply the cross emulator only to the inspector.
    add_test(NAME inspect.installations COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check_installations.py"
        "$<TARGET_FILE:reht2_inspect>" --runner ${CMAKE_CROSSCOMPILING_EMULATOR})
    if(REHT2_GLES2)
        set(view_options --graphics)
    endif()
    add_test(NAME view.installations COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check_view.py"
        "$<TARGET_FILE:reht2_view>" ${view_options} --runner ${CMAKE_CROSSCOMPILING_EMULATOR})
    add_test(NAME trip.installations COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check_trip.py" record
        "$<TARGET_FILE:reht2_trip>" ${view_options} --runner ${CMAKE_CROSSCOMPILING_EMULATOR})
    add_test(NAME delivery.installations COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check_delivery.py" "$<TARGET_FILE:reht2_delivery>"
        --runner ${CMAKE_CROSSCOMPILING_EMULATOR})
    set_tests_properties(inspect.installations view.installations trip.installations delivery.installations
        PROPERTIES LABELS local TIMEOUT 300)
endif()
