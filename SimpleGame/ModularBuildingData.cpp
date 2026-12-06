#include "stdafx.h"
#include "ModularBuildingModel.h"
// Generated runtime geometry from the modular building export catalogs.
namespace ModularBuildings {
const std::vector<Bounds>& GroundRectangles(int id) {
    static const std::vector<Bounds> empty;
    static const std::array<std::vector<Bounds>,Count-LivingCount> values={{
        { // fabrication_repair_workshop
            {{-12.00000f,-8.55000f,0.35000f},{-3.30000f,9.00000f,7.80000f}}, // main_repair_bay body
            {{-3.30000f,-8.25000f,0.35000f},{4.50000f,8.60000f,7.25000f}}, // auxiliary_repair_bay body
            {{4.50000f,-7.60000f,0.35000f},{12.00000f,8.60000f,5.40000f}}, // operator_block body
            {{-10.05000f,-9.00000f,0.35000f},{-9.70000f,-8.35000f,5.20000f}}, // entry_A_portal portal_pier
            {{-5.10000f,-9.00000f,0.35000f},{-4.75000f,-8.35000f,5.20000f}}, // entry_A_portal portal_pier
            {{-2.00000f,-8.75000f,0.35000f},{-1.65000f,-8.05000f,5.20000f}}, // entry_B_portal portal_pier
            {{2.95000f,-8.75000f,0.35000f},{3.30000f,-8.05000f,5.20000f}}, // entry_B_portal portal_pier
            {{8.90000f,-7.80000f,0.35000f},{9.25000f,-7.40000f,3.30000f}}, // entry_C_portal portal_pier
            {{10.75000f,-7.80000f,0.35000f},{11.10000f,-7.40000f,3.30000f}}, // entry_C_portal portal_pier
        },
        { // mineral_extraction_sorting
            {{-26.00000f,-6.50000f,0.45000f},{-5.60000f,15.40000f,6.20000f}}, // ore_receiving_base body
            {{-0.35000f,-15.00000f,0.45000f},{26.00000f,16.00000f,10.65000f}}, // sorting_body body
            {{7.00000f,-16.00000f,0.45000f},{7.35000f,-14.80000f,5.70000f}}, // entry_B_portal portal_pier
            {{13.55000f,-16.00000f,0.45000f},{13.90000f,-14.80000f,5.70000f}}, // entry_B_portal portal_pier
            {{21.25000f,-15.00000f,0.45000f},{21.60000f,-14.65000f,3.70000f}}, // entry_C_portal portal_pier
            {{23.40000f,-15.00000f,0.45000f},{23.75000f,-14.65000f,3.70000f}}, // entry_C_portal portal_pier
        },
        { // waste_resource_recovery
            {{-28.00000f,-16.28000f,0.42000f},{-5.00000f,11.00000f,11.00000f}}, // intake_block body
            {{0.00000f,-13.30000f,0.42000f},{28.00000f,17.00000f,10.00000f}}, // recovery_block body
            {{-22.75000f,-17.00000f,0.42000f},{-22.40000f,-16.08000f,5.97000f}}, // entry_A_portal portal_pier
            {{-15.40000f,-17.00000f,0.42000f},{-15.05000f,-16.08000f,5.97000f}}, // entry_A_portal portal_pier
            {{6.00000f,-14.60000f,0.42000f},{6.35000f,-13.10000f,5.67000f}}, // entry_B_portal portal_pier
            {{12.55000f,-14.60000f,0.42000f},{12.90000f,-13.10000f,5.67000f}}, // entry_B_portal portal_pier
            {{23.05000f,-13.50000f,0.42000f},{23.40000f,-13.10000f,3.67000f}}, // entry_C_portal portal_pier
            {{25.20000f,-13.50000f,0.42000f},{25.55000f,-13.10000f,3.67000f}}, // entry_C_portal portal_pier
        },
        { // metal_refining_alloy_plant
            {{-30.00000f,-19.00000f,0.28000f},{23.00000f,19.00000f,11.00000f}}, // refining_hall body
            {{-25.00000f,-19.00000f,0.28000f},{-22.10000f,-15.70000f,8.30000f}}, // cargo_portal portal_pier
            {{-10.90000f,-19.00000f,0.28000f},{-8.00000f,-15.70000f,8.30000f}}, // cargo_portal portal_pier
            {{23.00000f,-19.00000f,0.28000f},{30.00000f,19.00000f,7.90000f}}, // east_service_annex body
            {{16.95000f,-19.00000f,0.28000f},{17.30000f,-18.65000f,3.53000f}}, // entry_B_portal portal_pier
            {{19.70000f,-19.00000f,0.28000f},{20.05000f,-18.65000f,3.53000f}}, // entry_B_portal portal_pier
        },
        { // advanced_materials_plant
            {{-28.00000f,-18.00000f,0.65000f},{-11.00000f,16.00000f,10.60000f}}, // west_enclosure body
            {{-8.00000f,-16.00000f,0.65000f},{8.00000f,18.00000f,12.00000f}}, // center_enclosure body
            {{11.00000f,-16.50000f,0.65000f},{28.00000f,15.00000f,10.80000f}}, // east_enclosure body
            {{-24.35000f,-18.00000f,0.65000f},{-23.10000f,-16.95000f,6.20000f}}, // entry_A_portal portal_pier
            {{-15.90000f,-18.00000f,0.65000f},{-14.65000f,-16.95000f,6.20000f}}, // entry_A_portal portal_pier
            {{18.95000f,-16.50000f,0.65000f},{19.40000f,-15.90000f,3.90000f}}, // entry_B_portal portal_pier
            {{21.60000f,-16.50000f,0.65000f},{22.05000f,-15.90000f,3.90000f}}, // entry_B_portal portal_pier
            {{-7.95000f,-17.10000f,0.00000f},{-4.55000f,-15.72000f,16.90000f}}, // central_front_pier_01 post
            {{4.50000f,-17.10000f,-0.00000f},{7.95000f,-15.72000f,16.90000f}}, // central_front_pier_02 post
            {{-4.54000f,-16.76000f,0.00000f},{-4.12000f,-15.96000f,16.90000f}}, // central_service_pier_01 post
            {{4.07000f,-16.76000f,-0.00000f},{4.49000f,-15.96000f,16.90000f}}, // central_service_pier_02 post
        },
        { // construction_components_factory
            {{-16.00000f,-17.00000f,0.24000f},{22.50000f,17.00000f,11.25000f}}, // main_fabrication_hall body
            {{-14.00000f,-17.00000f,0.24000f},{-13.05000f,-14.20000f,8.45000f}}, // dispatch_frame_01 portal_pier
            {{-4.45000f,-17.00000f,0.24000f},{-3.50000f,-14.20000f,8.45000f}}, // dispatch_frame_01 portal_pier
            {{-33.00000f,-17.00000f,0.24000f},{-16.00000f,17.00000f,10.70000f}}, // west_components_wing body
            {{22.50000f,-17.00000f,0.24000f},{33.00000f,17.00000f,7.40000f}}, // east_worker_wing body
            {{-2.75000f,-17.00000f,0.24000f},{-1.80000f,-14.20000f,8.45000f}}, // dispatch_frame_02 portal_pier
            {{6.80000f,-17.00000f,0.24000f},{7.75000f,-14.20000f,8.45000f}}, // dispatch_frame_02 portal_pier
            {{8.50000f,-17.00000f,0.24000f},{9.45000f,-14.20000f,8.45000f}}, // dispatch_frame_03 portal_pier
            {{18.05000f,-17.00000f,0.24000f},{19.00000f,-14.20000f,8.45000f}}, // dispatch_frame_03 portal_pier
            {{26.95000f,-17.00000f,0.24000f},{27.30000f,-16.65000f,3.49000f}}, // entry_D_portal portal_pier
            {{29.70000f,-17.00000f,0.24000f},{30.05000f,-16.65000f,3.49000f}}, // entry_D_portal portal_pier
        },
        { // precision_parts_works
            {{-19.20000f,-11.40000f,0.60000f},{7.80000f,12.40000f,9.50000f}}, // machining_hall body
            {{7.80000f,-11.40000f,0.60000f},{20.00000f,12.40000f,9.50000f}}, // east_staff_wing body
            {{-15.65000f,-13.00000f,0.60000f},{-15.30000f,-11.20000f,4.45000f}}, // entry_A_portal portal_pier
            {{-11.50000f,-13.00000f,0.60000f},{-11.15000f,-11.20000f,4.45000f}}, // entry_A_portal portal_pier
            {{-6.15000f,-13.00000f,0.60000f},{-5.80000f,-11.20000f,4.45000f}}, // entry_B_portal portal_pier
            {{-2.00000f,-13.00000f,0.60000f},{-1.65000f,-11.20000f,4.45000f}}, // entry_B_portal portal_pier
            {{16.45000f,-13.00000f,0.60000f},{16.80000f,-11.20000f,3.55000f}}, // entry_C_portal portal_pier
            {{18.80000f,-13.00000f,0.60000f},{19.15000f,-11.20000f,3.55000f}}, // entry_C_portal portal_pier
            {{-18.02000f,-12.65000f,0.60000f},{-17.18000f,-11.42000f,0.76000f}}, // vibration_bearing_foot_01 post
            {{-10.32000f,-12.65000f,0.60000f},{-9.48000f,-11.42000f,0.76000f}}, // vibration_bearing_foot_02 post
            {{-0.32000f,-12.65000f,0.60000f},{0.52000f,-11.42000f,0.76000f}}, // vibration_bearing_foot_03 post
            {{10.38000f,-12.65000f,0.60000f},{11.22000f,-11.42000f,0.76000f}}, // vibration_bearing_foot_04 post
        },
        { // civil_assembly_works
            {{-36.00000f,-17.70000f,0.45000f},{22.00000f,21.50000f,15.20000f}}, // heavy_assembly_hall body
            {{-27.70000f,-21.25000f,0.45000f},{-25.15000f,-17.30000f,11.45000f}}, // shipment_gate_left portal_pier
            {{-13.15000f,-21.25000f,0.45000f},{-10.60000f,-17.30000f,11.45000f}}, // shipment_gate_left portal_pier
            {{22.00000f,-22.00000f,0.45000f},{36.40000f,2.00000f,7.40000f}}, // operator_cuboid body
            {{-5.70000f,-21.25000f,0.45000f},{-3.15000f,-17.30000f,11.45000f}}, // shipment_gate_right portal_pier
            {{8.85000f,-21.25000f,0.45000f},{11.40000f,-17.30000f,11.45000f}}, // shipment_gate_right portal_pier
            {{25.00000f,11.50000f,0.45000f},{35.90000f,21.50000f,10.10000f}}, // high_service_base body
            {{-32.80000f,-22.00000f,0.45000f},{-29.90000f,-19.30000f,14.10000f}}, // gantry_left_post post
            {{14.80000f,-22.00000f,0.45000f},{17.70000f,-19.30000f,14.10000f}}, // gantry_right_post post
            {{28.35000f,-22.00000f,0.45000f},{28.70000f,-21.65000f,3.80000f}}, // entry_C_portal portal_pier
            {{31.30000f,-22.00000f,0.45000f},{31.65000f,-21.65000f,3.80000f}}, // entry_C_portal portal_pier
        },
        { // electronics_optical_works
            {{-21.30000f,-14.10000f,0.42000f},{-3.60000f,10.40000f,8.90000f}}, // west_electronics_block body
            {{-3.60000f,-14.10000f,0.42000f},{7.60000f,10.40000f,8.35000f}}, // center_instrument_block body
            {{7.60000f,-14.75000f,0.42000f},{22.00000f,15.00000f,7.82000f}}, // east_staff_block body
            {{-16.80000f,-15.00000f,0.42000f},{-16.45000f,-13.90000f,5.07000f}}, // entry_A_portal portal_pier
            {{-9.95000f,-15.00000f,0.42000f},{-9.60000f,-13.90000f,5.07000f}}, // entry_A_portal portal_pier
            {{1.85000f,-15.00000f,0.42000f},{2.20000f,-13.90000f,4.07000f}}, // entry_B_portal portal_pier
            {{6.00000f,-15.00000f,0.42000f},{6.35000f,-13.90000f,4.07000f}}, // entry_B_portal portal_pier
            {{15.25000f,-14.75000f,0.42000f},{15.60000f,-14.40000f,3.37000f}}, // entry_C_portal portal_pier
            {{17.60000f,-14.75000f,0.42000f},{17.95000f,-14.40000f,3.37000f}}, // entry_C_portal portal_pier
        },
        { // microfabrication_factory
            {{-32.00000f,-18.00000f,0.50000f},{32.00000f,20.00000f,10.80000f}}, // fab_enclosure body
            {{-24.00000f,-20.00000f,0.50000f},{-8.00000f,-13.90000f,6.65000f}}, // freight_load_lock body
            {{15.00000f,-19.88000f,0.50000f},{26.00000f,-14.20000f,4.65000f}}, // personnel_vestibule body
            {{-19.35000f,-20.00000f,0.50000f},{-19.00000f,-17.80000f,5.45000f}}, // entry_A_portal portal_pier
            {{-13.00000f,-20.00000f,0.50000f},{-12.65000f,-17.80000f,5.45000f}}, // entry_A_portal portal_pier
            {{18.95000f,-19.88000f,0.50000f},{19.30000f,-17.80000f,3.75000f}}, // entry_B_portal portal_pier
            {{21.70000f,-19.88000f,0.50000f},{22.05000f,-17.80000f,3.75000f}}, // entry_B_portal portal_pier
        },
        { // biomaterials_pharma_factory
            {{-24.00000f,-15.20000f,0.45000f},{0.00000f,13.00000f,10.80000f}}, // logistics_block body
            {{0.00000f,-13.00000f,0.45000f},{24.00000f,17.00000f,10.10000f}}, // sealed_volume body
            {{-21.00000f,-17.00000f,0.45000f},{-9.00000f,-12.00000f,5.60000f}}, // cold_dispatch body
            {{11.00000f,-15.80000f,0.45000f},{21.00000f,-10.10000f,4.35000f}}, // entry_vestibule body
            {{-18.05000f,-17.00000f,0.45000f},{-17.70000f,-15.00000f,4.90000f}}, // entry_A_portal portal_pier
            {{-12.30000f,-17.00000f,0.45000f},{-11.95000f,-15.00000f,4.90000f}}, // entry_A_portal portal_pier
            {{14.45000f,-15.80000f,0.45000f},{14.80000f,-12.80000f,3.65000f}}, // entry_B_portal portal_pier
            {{17.20000f,-15.80000f,0.45000f},{17.55000f,-12.80000f,3.65000f}}, // entry_B_portal portal_pier
        },
        { // city_administration_hall
            {{-19.00000f,-12.50000f,0.34000f},{4.00000f,4.00000f,4.55000f}}, // public_lobby body
            {{4.00000f,-9.50000f,0.34000f},{19.00000f,12.50000f,7.35000f}}, // east_service_volume body
            {{-12.00000f,-12.50000f,0.34000f},{-11.70000f,-12.15000f,3.49000f}}, // entry_A_portal portal_pier
            {{-5.30000f,-12.50000f,0.34000f},{-5.00000f,-12.15000f,3.49000f}}, // entry_A_portal portal_pier
            {{12.50000f,-9.50000f,0.34000f},{12.80000f,-9.15000f,3.09000f}}, // entry_B_portal portal_pier
            {{15.20000f,-9.50000f,0.34000f},{15.50000f,-9.15000f,3.09000f}}, // entry_B_portal portal_pier
        },
        { // central_government_office
            {{-31.00000f,-15.70000f,0.72000f},{31.00000f,8.00000f,8.55000f}}, // front_office_podium body
            {{-31.00000f,8.00000f,0.72000f},{31.00000f,20.00000f,8.55000f}}, // rear_podium_support body
            {{-8.00000f,-15.70000f,1.14000f},{-2.40000f,-13.60000f,4.74000f}}, // central_entry_frame portal_pier
            {{2.40000f,-15.70000f,1.14000f},{8.00000f,-13.60000f,4.74000f}}, // central_entry_frame portal_pier
            {{20.65000f,-15.70000f,0.72000f},{20.95000f,-15.35000f,3.92000f}}, // entry_B_portal portal_pier
            {{24.55000f,-15.70000f,0.72000f},{24.85000f,-15.35000f,3.92000f}}, // entry_B_portal portal_pier
            {{-31.00000f,-20.00000f,0.00000f},{31.00000f,20.00000f,0.72000f}}, // raised_platform raised_plinth
        },
        { // national_archive
            {{-22.00000f,-15.00000f,0.30000f},{1.00000f,2.50000f,5.15000f}}, // reading_hall body
            {{1.00000f,-13.50000f,0.30000f},{22.00000f,15.00000f,8.30000f}}, // sealed_lower_volume body
            {{-22.00000f,2.50000f,0.30000f},{1.00000f,15.00000f,10.10000f}}, // rear_vault_support body
            {{-14.20000f,-15.00000f,0.30000f},{-13.90000f,-14.65000f,3.25000f}}, // entry_A_portal portal_pier
            {{-9.10000f,-15.00000f,0.30000f},{-8.80000f,-14.65000f,3.25000f}}, // entry_A_portal portal_pier
            {{12.20000f,-13.50000f,0.30000f},{12.50000f,-13.15000f,3.40000f}}, // entry_B_portal portal_pier
            {{15.50000f,-13.50000f,0.30000f},{15.80000f,-13.15000f,3.40000f}}, // entry_B_portal portal_pier
        },
        { // community_police_station
            {{-17.00000f,-12.00000f,0.24000f},{-0.60000f,5.20000f,4.85000f}}, // community_lobby body
            {{-0.60000f,-12.00000f,0.24000f},{17.00000f,6.50000f,5.45000f}}, // fleet_vehicle_volume body
            {{-11.10000f,-12.00000f,0.24000f},{-10.80000f,-11.65000f,3.19000f}}, // entry_A_portal portal_pier
            {{-6.40000f,-12.00000f,0.24000f},{-6.10000f,-11.65000f,3.19000f}}, // entry_A_portal portal_pier
            {{1.30000f,-12.00000f,0.24000f},{1.60000f,-11.65000f,4.44000f}}, // entry_B_portal portal_pier
            {{6.80000f,-12.00000f,0.24000f},{7.10000f,-11.65000f,4.44000f}}, // entry_B_portal portal_pier
            {{9.10000f,-12.00000f,0.24000f},{9.40000f,-11.65000f,4.44000f}}, // entry_C_portal portal_pier
            {{14.60000f,-12.00000f,0.24000f},{14.90000f,-11.65000f,4.44000f}}, // entry_C_portal portal_pier
        },
        { // fire_rescue_station
            {{-17.00000f,-11.40000f,0.32000f},{9.70000f,12.50000f,9.40000f}}, // response_hall body
            {{-17.00000f,-12.50000f,0.32000f},{-15.20000f,-8.90000f,5.07000f}}, // response_fascia portal_pier
            {{-10.00000f,-12.50000f,0.32000f},{-6.80000f,-8.90000f,5.07000f}}, // response_fascia portal_pier
            {{-1.60000f,-12.50000f,0.32000f},{1.60000f,-8.90000f,5.07000f}}, // response_fascia portal_pier
            {{6.80000f,-12.50000f,0.32000f},{9.00000f,-8.90000f,5.07000f}}, // response_fascia portal_pier
            {{10.30000f,-11.10000f,0.32000f},{16.70000f,-6.30000f,4.30000f}}, // public_entry body
            {{9.70000f,-6.30000f,0.32000f},{17.00000f,12.50000f,6.62000f}}, // east_station_wing body
            {{12.10000f,-11.10000f,0.32000f},{12.40000f,-6.10000f,2.97000f}}, // entry_D_portal portal_pier
            {{14.60000f,-11.10000f,0.32000f},{14.90000f,-6.10000f,2.97000f}}, // entry_D_portal portal_pier
        },
        { // peacetime_garrison
            {{-24.00000f,-12.50000f,0.35000f},{1.00000f,16.00000f,11.60000f}}, // west_residence body
            {{3.00000f,-12.00000f,0.35000f},{24.00000f,15.00000f,10.40000f}}, // east_admin body
            {{-2.00000f,-12.30000f,0.35000f},{7.00000f,8.00000f,10.10000f}}, // connecting_gallery body
            {{-23.00000f,-16.00000f,0.35000f},{-10.00000f,-7.80000f,5.80000f}}, // receiving_garage body
            {{10.00000f,-15.00000f,0.35000f},{23.00000f,-7.70000f,4.40000f}}, // public_entrance body
            {{-19.80000f,-16.00000f,0.35000f},{-19.50000f,-12.30000f,4.60000f}}, // entry_A_portal portal_pier
            {{-13.50000f,-16.00000f,0.35000f},{-13.20000f,-12.30000f,4.60000f}}, // entry_A_portal portal_pier
            {{14.70000f,-15.00000f,0.35000f},{15.00000f,-11.80000f,3.15000f}}, // entry_B_portal portal_pier
            {{18.00000f,-15.00000f,0.35000f},{18.30000f,-11.80000f,3.15000f}}, // entry_B_portal portal_pier
            {{-7.30000f,15.65000f,0.35000f},{-7.00000f,16.00000f,3.00000f}}, // entry_C_portal portal_pier
            {{-5.00000f,15.65000f,0.35000f},{-4.70000f,16.00000f,3.00000f}}, // entry_C_portal portal_pier
        },
        { // information_electronics_institute
            {{-21.00000f,-13.75000f,0.42000f},{-4.00000f,14.00000f,11.40000f}}, // west_research_wing body
            {{1.80000f,-12.70000f,0.42000f},{21.00000f,14.00000f,9.35000f}}, // east_research_wing body
            {{6.80000f,-14.00000f,0.42000f},{18.90000f,-9.20000f,4.35000f}}, // public_lobby body
            {{11.30000f,-14.00000f,0.42000f},{11.60000f,-12.50000f,3.22000f}}, // entry_A_portal portal_pier
            {{14.40000f,-14.00000f,0.42000f},{14.70000f,-12.50000f,3.22000f}}, // entry_A_portal portal_pier
            {{-16.80000f,-14.00000f,0.42000f},{-16.50000f,-13.55000f,3.32000f}}, // entry_B_portal portal_pier
            {{-13.90000f,-14.00000f,0.42000f},{-13.60000f,-13.55000f,3.32000f}}, // entry_B_portal portal_pier
            {{11.10000f,13.65000f,0.42000f},{11.40000f,14.00000f,4.22000f}}, // entry_C_portal portal_pier
            {{15.40000f,13.65000f,0.42000f},{15.70000f,14.00000f,4.22000f}}, // entry_C_portal portal_pier
        },
        { // mechanical_applied_physics_institute
            {{-16.50000f,-16.55000f,0.50000f},{9.40000f,17.00000f,13.20000f}}, // high_experiment_hall body
            {{-25.00000f,-5.50000f,0.50000f},{-13.80000f,14.40000f,17.20000f}}, // metrology_tower body
            {{-13.00000f,-17.00000f,0.50000f},{-10.00000f,-14.00000f,7.95000f}}, // large_portal_frame portal_pier
            {{0.40000f,-17.00000f,0.50000f},{3.70000f,-14.00000f,7.95000f}}, // large_portal_frame portal_pier
            {{8.50000f,-17.00000f,0.50000f},{18.20000f,-10.50000f,4.40000f}}, // public_vestibule body
            {{9.40000f,-9.00000f,0.50000f},{25.00000f,17.00000f,7.10000f}}, // rear_observation_support body
            {{11.50000f,-17.00000f,0.50000f},{11.80000f,-8.80000f,3.35000f}}, // entry_B_portal portal_pier
            {{14.60000f,-17.00000f,0.50000f},{14.90000f,-8.80000f,3.35000f}}, // entry_B_portal portal_pier
            {{-7.20000f,16.65000f,0.50000f},{-6.90000f,17.00000f,4.90000f}}, // entry_C_portal portal_pier
            {{-2.30000f,16.65000f,0.50000f},{-2.00000f,17.00000f,4.90000f}}, // entry_C_portal portal_pier
        },
        { // materials_nanotechnology_institute
            {{-21.00000f,-14.50000f,0.40000f},{3.50000f,15.00000f,11.80000f}}, // west_analysis_block body
            {{4.50000f,-13.60000f,0.40000f},{21.00000f,15.00000f,9.45000f}}, // east_analysis_block body
            {{-13.90000f,-15.00000f,0.73000f},{-12.05000f,-12.85000f,1.10000f}}, // sample_portal portal_pier
            {{-12.05000f,-15.00000f,0.73000f},{-10.45000f,-12.85000f,1.10000f}}, // sample_portal portal_sill
            {{-10.45000f,-15.00000f,0.73000f},{-8.60000f,-12.85000f,1.10000f}}, // sample_portal portal_pier
            {{9.50000f,-15.00000f,0.40000f},{19.20000f,-10.80000f,3.90000f}}, // entry_vestibule body
            {{12.87500f,-15.00000f,0.40000f},{13.17500f,-13.40000f,3.15000f}}, // entry_B_portal portal_pier
            {{15.62500f,-15.00000f,0.40000f},{15.92500f,-13.40000f,3.15000f}}, // entry_B_portal portal_pier
            {{9.30000f,14.65000f,0.40000f},{9.60000f,15.00000f,3.75000f}}, // entry_C_portal portal_pier
            {{13.20000f,14.65000f,0.40000f},{13.50000f,15.00000f,3.75000f}}, // entry_C_portal portal_pier
            {{3.50000f,-14.30000f,0.40000f},{4.50000f,-12.80000f,10.40000f}}, // photo_central_glazed_link body
        },
        { // life_environment_institute
            {{-23.00000f,-15.75000f,0.45000f},{2.60000f,7.60000f,8.65000f}}, // environmental_observation body
            {{1.10000f,-13.60000f,0.45000f},{23.00000f,16.00000f,11.40000f}}, // enclosed_research_wing body
            {{8.60000f,-16.00000f,0.45000f},{20.00000f,-10.60000f,4.35000f}}, // public_entrance body
            {{12.70000f,-16.00000f,0.45000f},{13.00000f,-13.40000f,3.30000f}}, // entry_A_portal portal_pier
            {{15.60000f,-16.00000f,0.45000f},{15.90000f,-13.40000f,3.30000f}}, // entry_A_portal portal_pier
            {{-23.00000f,-2.20000f,0.45000f},{-22.65000f,-1.90000f,2.85000f}}, // entry_B_portal portal_pier
            {{-23.00000f,-0.10000f,0.45000f},{-22.65000f,0.20000f,2.85000f}}, // entry_B_portal portal_pier
            {{11.15000f,15.65000f,0.45000f},{11.45000f,16.00000f,3.70000f}}, // entry_C_portal portal_pier
            {{14.95000f,15.65000f,0.45000f},{15.25000f,16.00000f,3.70000f}}, // entry_C_portal portal_pier
        },
        { // integrated_power_facility
            {{-31.00000f,-13.00000f,0.45000f},{31.00000f,19.00000f,10.20000f}}, // power_main_enclosure body
            {{-19.20000f,-18.65000f,0.45000f},{-6.40000f,-10.20000f,7.15000f}}, // convert_module_a equipment
            {{-30.70000f,-17.95000f,0.45000f},{-20.20000f,-9.80000f,7.80000f}}, // cargo_connector body
            {{22.20000f,-19.00000f,0.45000f},{30.60000f,-11.80000f,4.35000f}}, // personnel_vestibule body
            {{-5.30000f,-18.65000f,0.45000f},{7.50000f,-10.20000f,7.15000f}}, // convert_module_b equipment
            {{8.60000f,-18.65000f,0.45000f},{21.40000f,-10.20000f,7.15000f}}, // convert_module_c equipment
            {{-28.50000f,-17.95000f,0.45000f},{-28.20000f,-12.80000f,4.95000f}}, // entry_A_portal portal_pier
            {{-22.60000f,-17.95000f,0.45000f},{-22.30000f,-12.80000f,4.95000f}}, // entry_A_portal portal_pier
            {{24.80000f,-19.00000f,0.45000f},{25.10000f,-12.80000f,3.25000f}}, // entry_B_portal portal_pier
            {{27.50000f,-19.00000f,0.45000f},{27.80000f,-12.80000f,3.25000f}}, // entry_B_portal portal_pier
            {{15.10000f,18.65000f,0.45000f},{15.40000f,19.00000f,3.65000f}}, // entry_C_portal portal_pier
            {{18.60000f,18.65000f,0.45000f},{18.90000f,19.00000f,3.65000f}}, // entry_C_portal portal_pier
        },
        { // integrated_water_facility
            {{-28.00000f,3.10000f,0.45000f},{28.00000f,19.00000f,9.80000f}}, // rear_utility_hall body
            {{10.00000f,-17.60000f,0.45000f},{28.00000f,6.40000f,8.35000f}}, // right_operations_hall body
            {{-26.70000f,-17.10000f,0.45000f},{9.80000f,-16.10000f,1.60000f}}, // basin_rim_front basin_wall
            {{-9.60000f,-16.10000f,0.45000f},{-8.30000f,1.40000f,1.60000f}}, // basin_divider basin_wall
            {{-26.70000f,-16.10000f,0.45000f},{-25.70000f,2.40000f,1.60000f}}, // basin_rim_west basin_wall
            {{8.80000f,-16.10000f,0.45000f},{9.80000f,2.40000f,1.60000f}}, // basin_rim_east basin_wall
            {{-25.70000f,1.40000f,0.45000f},{8.80000f,2.40000f,1.60000f}}, // basin_rim_rear basin_wall
            {{-25.70000f,-16.10000f,1.18000f},{-9.60000f,1.40000f,1.26000f}}, // open_water_basin_a water_basin
            {{-8.30000f,-16.10000f,1.18000f},{8.80000f,1.40000f,1.26000f}}, // open_water_basin_b water_basin
            {{15.30000f,-19.00000f,0.45000f},{25.50000f,-14.20000f,4.15000f}}, // operations_entry body
            {{18.85000f,-19.00000f,0.45000f},{19.15000f,-17.40000f,3.25000f}}, // entry_A_portal portal_pier
            {{21.65000f,-19.00000f,0.45000f},{21.95000f,-17.40000f,3.25000f}}, // entry_A_portal portal_pier
            {{27.65000f,6.80000f,0.45000f},{28.00000f,7.10000f,4.55000f}}, // entry_B_portal portal_pier
            {{27.65000f,11.90000f,0.45000f},{28.00000f,12.20000f,4.55000f}}, // entry_B_portal portal_pier
        },
        { // telecom_exchange_control_station
            {{-21.00000f,-10.80000f,0.36000f},{-1.00000f,14.00000f,9.20000f}}, // exchange_block body
            {{4.00000f,-11.60000f,0.36000f},{21.00000f,12.00000f,10.80000f}}, // control_block body
            {{8.00000f,-14.00000f,0.36000f},{19.70000f,-8.50000f,4.30000f}}, // right_glazed_entry body
            {{-14.35000f,-13.00000f,0.36000f},{-14.05000f,-10.60000f,4.16000f}}, // entry_A_portal portal_pier
            {{-8.95000f,-13.00000f,0.36000f},{-8.65000f,-10.60000f,4.16000f}}, // entry_A_portal portal_pier
            {{-0.95000f,-9.10000f,0.36000f},{-0.65000f,-8.75000f,4.36000f}}, // entry_B_portal portal_pier
            {{3.65000f,-9.10000f,0.36000f},{3.95000f,-8.75000f,4.36000f}}, // entry_B_portal portal_pier
            {{12.40000f,-14.00000f,0.36000f},{12.70000f,-11.40000f,3.16000f}}, // entry_C_portal portal_pier
            {{15.30000f,-14.00000f,0.36000f},{15.60000f,-11.40000f,3.16000f}}, // entry_C_portal portal_pier
        },
        { // compute_data_center
            {{-26.00000f,-10.40000f,0.44000f},{26.00000f,17.00000f,13.20000f}}, // compute_block body
            {{-25.00000f,-15.60000f,0.44000f},{-14.20000f,-8.60000f,7.20000f}}, // cooling_bank_a equipment
            {{11.20000f,-17.00000f,0.44000f},{19.80000f,-10.00000f,4.15000f}}, // entry_glass_slot body
            {{20.70000f,-16.18000f,0.44000f},{21.50000f,-5.60000f,4.74000f}}, // front_service_frame portal_pier
            {{25.10000f,-16.18000f,0.44000f},{26.00000f,-5.60000f,4.74000f}}, // front_service_frame portal_pier
            {{-13.00000f,-15.60000f,0.44000f},{-2.20000f,-8.60000f,7.20000f}}, // cooling_bank_b equipment
            {{-1.00000f,-15.60000f,0.44000f},{9.80000f,-8.60000f,7.20000f}}, // cooling_bank_c equipment
            {{14.00000f,-17.00000f,0.44000f},{14.30000f,-10.20000f,3.24000f}}, // entry_A_portal portal_pier
            {{16.70000f,-17.00000f,0.44000f},{17.00000f,-10.20000f,3.24000f}}, // entry_A_portal portal_pier
        },
        { // public_broadcast_warning_station
            {{-19.00000f,-11.70000f,0.36000f},{10.00000f,14.00000f,10.60000f}}, // broadcast_hall body
            {{-19.00000f,-12.00000f,0.36000f},{-14.20000f,-8.30000f,4.36000f}}, // service_portal portal_pier
            {{-19.00000f,-3.50000f,0.36000f},{-14.20000f,-1.00000f,4.36000f}}, // service_portal portal_pier
            {{3.00000f,-14.00000f,0.36000f},{19.00000f,-6.80000f,5.50000f}}, // public_foyer body
            {{10.00000f,-6.80000f,0.36000f},{19.00000f,14.00000f,7.86000f}}, // foyer_rear_support body
            {{11.20000f,-14.00000f,0.36000f},{11.50000f,-6.60000f,3.11000f}}, // entry_B_portal portal_pier
            {{14.50000f,-14.00000f,0.36000f},{14.80000f,-6.60000f,3.11000f}}, // entry_B_portal portal_pier
            {{2.60000f,13.65000f,0.36000f},{2.90000f,14.00000f,3.16000f}}, // entry_C_portal portal_pier
            {{5.10000f,13.65000f,0.36000f},{5.40000f,14.00000f,3.16000f}}, // entry_C_portal portal_pier
            {{-0.40000f,-13.55000f,0.00000f},{0.45000f,-12.70000f,5.50000f}}, // canopy_west_support body
            {{15.50000f,-13.55000f,0.36000f},{16.35000f,-12.70000f,5.50000f}}, // canopy_east_support body
        },
    }};
    return id>=LivingCount && id<Count ? values[id-LivingCount] : empty;
}
const std::vector<Anchor>& ApproachAnchors(int id) {
    static const std::vector<Anchor> empty;
    static const std::array<std::vector<Anchor>,Count-LivingCount> values={{
        { // fabrication_repair_workshop
            {"dock_A",1,{-7.40000f,-9.00000f,0.35000f},4.60000f,4.40000f,8.00000f,"passage"},
            {"dock_B",1,{0.65000f,-8.75000f,0.35000f},4.60000f,4.40000f,8.00000f,"passage"},
            {"entry_main",1,{10.00000f,-7.80000f,0.35000f},1.50000f,2.50000f,3.00000f,"passage"},
        },
        { // mineral_extraction_sorting
            {"dock_A",3,{-26.00000f,7.30000f,0.45000f},5.80000f,4.00000f,11.00000f,"passage"},
            {"dock_B",1,{10.45000f,-16.00000f,0.45000f},6.20000f,4.80000f,11.00000f,"passage"},
            {"entry_main",1,{22.50000f,-15.00000f,0.45000f},1.80000f,2.80000f,3.20000f,"passage"},
        },
        { // waste_resource_recovery
            {"dock_A",1,{-18.90000f,-17.00000f,0.42000f},7.00000f,5.10000f,12.00000f,"passage"},
            {"dock_B",1,{9.45000f,-14.60000f,0.42000f},6.20000f,4.80000f,11.00000f,"passage"},
            {"entry_main",1,{24.30000f,-13.50000f,0.42000f},1.80000f,2.80000f,3.00000f,"passage"},
        },
        { // metal_refining_alloy_plant
            {"dock_A",1,{-16.50000f,-19.00000f,0.28000f},11.20000f,6.60000f,12.00000f,"passage"},
            {"entry_main",1,{18.50000f,-19.00000f,0.28000f},2.40000f,2.80000f,3.00000f,"passage"},
            {"entry_service",4,{30.00000f,10.00000f,0.28000f},3.00000f,3.20000f,5.00000f,"passage"},
        },
        { // advanced_materials_plant
            {"dock_A",1,{-19.50000f,-18.00000f,0.65000f},7.20000f,4.50000f,9.00000f,"passage"},
            {"entry_main",1,{20.50000f,-16.50000f,0.65000f},2.20000f,2.80000f,4.00000f,"passage"},
            {"entry_service",4,{28.00000f,6.00000f,0.65000f},2.40000f,2.80000f,4.00000f,"passage"},
        },
        { // construction_components_factory
            {"dock_A",1,{-8.75000f,-17.00000f,0.24000f},8.60000f,7.10000f,12.00000f,"passage"},
            {"dock_B",1,{2.50000f,-17.00000f,0.24000f},8.60000f,7.10000f,12.00000f,"passage"},
            {"dock_C",1,{13.75000f,-17.00000f,0.24000f},8.60000f,7.10000f,12.00000f,"passage"},
            {"entry_main",1,{28.50000f,-17.00000f,0.24000f},2.40000f,2.80000f,3.00000f,"passage"},
        },
        { // precision_parts_works
            {"dock_A",1,{-13.40000f,-13.00000f,0.60000f},3.80000f,3.40000f,8.00000f,"passage"},
            {"dock_B",1,{-3.90000f,-13.00000f,0.60000f},3.80000f,3.40000f,8.00000f,"passage"},
            {"entry_main",1,{17.80000f,-13.00000f,0.60000f},2.00000f,2.50000f,3.00000f,"passage"},
        },
        { // civil_assembly_works
            {"dock_A",1,{-19.15000f,-21.25000f,0.45000f},12.00000f,9.00000f,26.00000f,"passage"},
            {"dock_B",1,{2.85000f,-21.25000f,0.45000f},12.00000f,9.00000f,26.00000f,"passage"},
            {"entry_main",1,{30.00000f,-22.00000f,0.45000f},2.60000f,2.90000f,4.00000f,"passage"},
        },
        { // electronics_optical_works
            {"dock_A",1,{-13.20000f,-15.00000f,0.42000f},6.50000f,4.20000f,12.00000f,"passage"},
            {"dock_B",1,{4.10000f,-15.00000f,0.42000f},3.80000f,3.20000f,7.00000f,"passage"},
            {"entry_main",1,{16.60000f,-14.75000f,0.42000f},2.00000f,2.50000f,3.00000f,"passage"},
        },
        { // microfabrication_factory
            {"dock_A",1,{-16.00000f,-20.00000f,0.50000f},6.00000f,4.50000f,14.00000f,"passage"},
            {"entry_main",1,{20.50000f,-19.88000f,0.50000f},2.40000f,2.80000f,5.00000f,"passage"},
            {"entry_service",2,{22.00000f,20.00000f,0.50000f},3.00000f,3.20000f,5.50000f,"passage"},
        },
        { // biomaterials_pharma_factory
            {"dock_A",1,{-15.00000f,-17.00000f,0.45000f},5.40000f,4.00000f,12.00000f,"passage"},
            {"entry_main",1,{16.00000f,-15.80000f,0.45000f},2.40000f,2.75000f,5.00000f,"passage"},
            {"entry_service",2,{12.00000f,17.00000f,0.45000f},3.00000f,3.20000f,5.50000f,"passage"},
        },
        { // city_administration_hall
            {"entry_main",1,{-8.50000f,-12.50000f,0.34000f},6.40000f,3.15000f,6.00000f,"pedestrian"},
            {"entry_B",1,{14.00000f,-9.50000f,0.34000f},2.40000f,2.75000f,4.00000f,"pedestrian"},
        },
        { // central_government_office
            {"entry_main",1,{0.00000f,-15.70000f,1.14000f},4.80000f,3.60000f,16.00000f,"pedestrian"},
            {"entry_B",1,{22.75000f,-15.70000f,0.72000f},3.60000f,3.20000f,8.00000f,"pedestrian"},
        },
        { // national_archive
            {"entry_main",1,{-11.50000f,-15.00000f,0.30000f},4.80000f,2.95000f,6.50000f,"pedestrian"},
            {"entry_B",1,{14.00000f,-13.50000f,0.30000f},3.00000f,3.10000f,8.00000f,"service"},
        },
        { // community_police_station
            {"entry_main",1,{-8.60000f,-12.00000f,0.24000f},4.40000f,2.95000f,5.50000f,"pedestrian"},
            {"entry_B",1,{4.20000f,-12.00000f,0.24000f},5.20000f,4.20000f,11.00000f,"service"},
            {"entry_C",1,{12.00000f,-12.00000f,0.24000f},5.20000f,4.20000f,11.00000f,"service"},
        },
        { // fire_rescue_station
            {"entry_A",1,{-12.60000f,-12.50000f,0.32000f},5.20000f,4.75000f,12.00000f,"service"},
            {"entry_B",1,{-4.20000f,-12.50000f,0.32000f},5.20000f,4.75000f,12.00000f,"service"},
            {"entry_C",1,{4.20000f,-12.50000f,0.32000f},5.20000f,4.75000f,12.00000f,"service"},
            {"entry_main",1,{13.50000f,-11.10000f,0.32000f},2.20000f,2.65000f,4.00000f,"pedestrian"},
        },
        { // peacetime_garrison
            {"entry_A",1,{-16.50000f,-16.00000f,0.35000f},6.00000f,4.25000f,12.00000f,"service"},
            {"entry_main",1,{16.50000f,-15.00000f,0.35000f},3.00000f,2.80000f,5.00000f,"pedestrian"},
            {"entry_C",2,{-6.00000f,16.00000f,0.35000f},2.00000f,2.65000f,4.00000f,"pedestrian"},
        },
        { // information_electronics_institute
            {"entry_main",1,{13.00000f,-14.00000f,0.42000f},2.80000f,2.80000f,4.80000f,"pedestrian"},
            {"entry_B",1,{-15.20000f,-14.00000f,0.42000f},2.60000f,2.90000f,5.50000f,"service"},
            {"entry_C",2,{13.40000f,14.00000f,0.42000f},4.00000f,3.80000f,9.00000f,"service"},
        },
        { // mechanical_applied_physics_institute
            {"entry_A",1,{-4.80000f,-17.00000f,0.50000f},10.40000f,7.45000f,18.00000f,"service"},
            {"entry_main",1,{13.20000f,-17.00000f,0.50000f},2.80000f,2.85000f,5.50000f,"pedestrian"},
            {"entry_C",2,{-4.60000f,17.00000f,0.50000f},4.60000f,4.40000f,9.00000f,"service"},
        },
        { // materials_nanotechnology_institute
            {"sample_transfer_A",1,{-11.25000f,-15.00000f,1.10000f},1.60000f,1.25000f,5.00000f,"sample_transfer"},
            {"entry_main",1,{14.40000f,-15.00000f,0.40000f},2.45000f,2.75000f,4.50000f,"pedestrian"},
            {"entry_C",2,{11.40000f,15.00000f,0.40000f},3.60000f,3.35000f,7.00000f,"service"},
        },
        { // life_environment_institute
            {"entry_main",1,{14.30000f,-16.00000f,0.45000f},2.60000f,2.85000f,5.00000f,"pedestrian"},
            {"entry_B",3,{-23.00000f,-1.00000f,0.45000f},1.80000f,2.40000f,4.00000f,"service"},
            {"entry_C",2,{13.20000f,16.00000f,0.45000f},3.50000f,3.25000f,7.00000f,"service"},
        },
        { // integrated_power_facility
            {"entry_A",1,{-25.40000f,-17.95000f,0.45000f},5.60000f,4.50000f,14.00000f,"service"},
            {"entry_main",1,{26.30000f,-19.00000f,0.45000f},2.40000f,2.80000f,4.00000f,"pedestrian"},
            {"entry_C",2,{17.00000f,19.00000f,0.45000f},3.20000f,3.20000f,6.00000f,"service"},
        },
        { // integrated_water_facility
            {"entry_main",1,{20.40000f,-19.00000f,0.45000f},2.50000f,2.80000f,4.00000f,"pedestrian"},
            {"entry_B",4,{28.00000f,9.50000f,0.45000f},4.80000f,4.10000f,11.00000f,"service"},
        },
        { // telecom_exchange_control_station
            {"entry_A",1,{-11.50000f,-13.00000f,0.36000f},5.10000f,3.80000f,10.00000f,"service"},
            {"entry_B",1,{1.50000f,-9.10000f,0.36000f},4.30000f,4.00000f,6.00000f,"service"},
            {"entry_main",1,{14.00000f,-14.00000f,0.36000f},2.60000f,2.80000f,4.00000f,"pedestrian"},
        },
        { // compute_data_center
            {"entry_main",1,{15.50000f,-17.00000f,0.44000f},2.40000f,2.80000f,4.50000f,"pedestrian"},
            {"entry_B",1,{23.30000f,-16.18000f,0.44000f},3.60000f,4.30000f,11.00000f,"service"},
        },
        { // public_broadcast_warning_station
            {"entry_A",3,{-19.00000f,-5.90000f,0.36000f},4.80000f,4.00000f,9.00000f,"service"},
            {"entry_main",1,{13.00000f,-14.00000f,0.36000f},3.00000f,2.75000f,5.50000f,"pedestrian"},
            {"entry_C",2,{4.00000f,14.00000f,0.36000f},2.20000f,2.80000f,4.00000f,"service"},
        },
    }};
    return id>=LivingCount && id<Count ? values[id-LivingCount] : empty;
}
Point MainPassageEnd(int id) {
    static const std::array<Point,Count-LivingCount> values={{
        {10.00000f,-7.00000f,0.35000f}, // fabrication_repair_workshop
        {22.50000f,-14.40000f,0.45000f}, // mineral_extraction_sorting
        {24.30000f,-12.70000f,0.42000f}, // waste_resource_recovery
        {18.50000f,-18.40000f,0.28000f}, // metal_refining_alloy_plant
        {20.50000f,-15.90000f,0.65000f}, // advanced_materials_plant
        {28.50000f,-16.40000f,0.24000f}, // construction_components_factory
        {17.80000f,-10.80000f,0.60000f}, // precision_parts_works
        {30.00000f,-21.40000f,0.45000f}, // civil_assembly_works
        {16.60000f,-14.15000f,0.42000f}, // electronics_optical_works
        {20.50000f,-17.40000f,0.50000f}, // microfabrication_factory
        {16.00000f,-12.40000f,0.45000f}, // biomaterials_pharma_factory
        {-8.50000f,-11.90000f,0.34000f}, // city_administration_hall
        {0.00000f,-15.10000f,1.14000f}, // central_government_office
        {-11.50000f,-14.40000f,0.30000f}, // national_archive
        {-8.60000f,-11.40000f,0.24000f}, // community_police_station
        {13.50000f,-5.70000f,0.32000f}, // fire_rescue_station
        {16.50000f,-11.40000f,0.35000f}, // peacetime_garrison
        {13.00000f,-12.10000f,0.42000f}, // information_electronics_institute
        {13.20000f,-8.40000f,0.50000f}, // mechanical_applied_physics_institute
        {14.40000f,-13.00000f,0.40000f}, // materials_nanotechnology_institute
        {14.30000f,-13.00000f,0.45000f}, // life_environment_institute
        {26.30000f,-12.40000f,0.45000f}, // integrated_power_facility
        {20.40000f,-17.00000f,0.45000f}, // integrated_water_facility
        {14.00000f,-11.00000f,0.36000f}, // telecom_exchange_control_station
        {15.50000f,-9.80000f,0.44000f}, // compute_data_center
        {13.00000f,-6.20000f,0.36000f}, // public_broadcast_warning_station
    }};
    return id>=LivingCount && id<Count ? values[id-LivingCount] : MainEntry(id).position;
}
}
