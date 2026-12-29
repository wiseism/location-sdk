#include "location_sdk/coordinates.hpp"

#include "test_framework.hpp"

namespace {

using namespace location_sdk;

const GeoPoint kHefei{31.8206, 117.2272, 30.0};
const GeoPoint kBeijing{39.9042, 116.4074, 50.0};

}  // namespace

TEST_CASE(geodetic_ecef_roundtrip) {
  const GeoPoint points[] = {kHefei, kBeijing, GeoPoint{0.0, 0.0, 0.0}, GeoPoint{-33.8688, 151.2093, 58.0},
                             GeoPoint{64.1466, -21.9426, 100.0}, GeoPoint{31.8206, 117.2272, -20.0}};
  for (const auto& p : points) {
    const GeoPoint round = ecef_to_geodetic(geodetic_to_ecef(p));
    CHECK_NEAR(round.latitude_deg, p.latitude_deg, 1e-9);
    CHECK_NEAR(round.longitude_deg, p.longitude_deg, 1e-9);
    CHECK_NEAR(round.altitude_m, p.altitude_m, 1e-4);
  }
}

TEST_CASE(geodetic_ecef_poles) {
  const GeoPoint north{90.0, 0.0, 100.0};
  const Vec3 ecef = geodetic_to_ecef(north);
  CHECK_NEAR(ecef.x, 0.0, 1e-6);
  CHECK_NEAR(ecef.y, 0.0, 1e-6);
  CHECK_NEAR(ecef.z, kWgs84SemiMinorAxisM + 100.0, 1e-4);
  const GeoPoint round = ecef_to_geodetic(ecef);
  CHECK_NEAR(round.latitude_deg, 90.0, 1e-9);
  CHECK_NEAR(round.altitude_m, 100.0, 1e-4);
}

TEST_CASE(local_enu_axes_point_north_and_east) {
  // 0.001 deg latitude ~= 111.2 m north.
  GeoPoint north = kHefei;
  north.latitude_deg += 0.001;
  const LocalPoint ln = geodetic_to_local(north, kHefei);
  CHECK_NEAR(ln.east_m, 0.0, 1e-3);
  CHECK_GT(ln.north_m, 110.0);
  CHECK_LT(ln.north_m, 112.0);
  CHECK_NEAR(ln.up_m, 0.0, 1e-2);

  // 0.001 deg longitude at lat 31.82 ~= 94.5 m east.
  GeoPoint east = kHefei;
  east.longitude_deg += 0.001;
  const LocalPoint le = geodetic_to_local(east, kHefei);
  CHECK_GT(le.east_m, 93.0);
  CHECK_LT(le.east_m, 96.0);
  CHECK_NEAR(le.north_m, 0.0, 1e-3);
}

TEST_CASE(local_enu_roundtrip) {
  const GeoPoint p{31.8216, 117.2281, 45.5};
  const LocalPoint local = geodetic_to_local(p, kHefei);
  const GeoPoint round = local_to_geodetic(local, kHefei);
  CHECK_NEAR(round.latitude_deg, p.latitude_deg, 1e-10);
  CHECK_NEAR(round.longitude_deg, p.longitude_deg, 1e-10);
  CHECK_NEAR(round.altitude_m, p.altitude_m, 1e-4);
  // ENU is a rigid transform: distance from origin matches geodetic distance.
  const double planar = std::hypot(local.east_m, local.north_m);
  CHECK_NEAR(planar, distance_m(p, kHefei), 0.05);
}

TEST_CASE(distance_haversine_vs_vincenty) {
  GeoPoint b = kHefei;
  b.latitude_deg += 0.1;  // ~11.1 km
  const double h = haversine_distance_m(kHefei, b);
  const double v = vincenty_distance_m(kHefei, b);
  CHECK_NEAR(v, 11088.5, 5.0);
  CHECK_REL_NEAR(v, h, 0.005);
  CHECK_EQ(distance_m(kHefei, kHefei), 0.0);
  // Symmetry.
  CHECK_NEAR(vincenty_distance_m(kHefei, b), vincenty_distance_m(b, kHefei), 1e-6);
}

TEST_CASE(bearing_and_destination) {
  GeoPoint north = kHefei;
  north.latitude_deg += 0.01;
  CHECK_NEAR(initial_bearing_deg(kHefei, north), 0.0, 0.05);
  GeoPoint east = kHefei;
  east.longitude_deg += 0.01;
  CHECK_NEAR(initial_bearing_deg(kHefei, east), 90.0, 0.1);

  const GeoPoint dest = destination_point(kHefei, 45.0, 1000.0);
  CHECK_NEAR(distance_m(kHefei, dest), 1000.0, 2.0);
  CHECK_NEAR(initial_bearing_deg(kHefei, dest), 45.0, 0.2);
}

TEST_CASE(gcj02_inside_china_is_shifted_and_invertible) {
  CHECK(!is_out_of_china(kHefei));
  const GeoPoint gcj = wgs84_to_gcj02(kHefei);
  const double offset = datum_offset_m(kHefei);
  CHECK_GT(offset, 100.0);
  CHECK_LT(offset, 1000.0);
  const GeoPoint back = gcj02_to_wgs84(gcj);
  CHECK_NEAR(back.latitude_deg, kHefei.latitude_deg, 1e-9);
  CHECK_NEAR(back.longitude_deg, kHefei.longitude_deg, 1e-9);
  CHECK_NEAR(back.altitude_m, kHefei.altitude_m, 1e-9);
}

TEST_CASE(gcj02_outside_china_is_identity) {
  const GeoPoint nyc{40.7128, -74.0060, 10.0};
  CHECK(is_out_of_china(nyc));
  const GeoPoint gcj = wgs84_to_gcj02(nyc);
  CHECK_NEAR(gcj.latitude_deg, nyc.latitude_deg, 0.0);
  CHECK_NEAR(gcj.longitude_deg, nyc.longitude_deg, 0.0);
  const GeoPoint back = gcj02_to_wgs84(nyc);
  CHECK_NEAR(back.latitude_deg, nyc.latitude_deg, 0.0);
  CHECK_NEAR(back.longitude_deg, nyc.longitude_deg, 0.0);
}

TEST_CASE(bd09_roundtrip_and_composition) {
  const GeoPoint gcj = wgs84_to_gcj02(kBeijing);
  const GeoPoint bd = gcj02_to_bd09(gcj);
  CHECK_GT(distance_m(gcj, bd), 50.0);
  const GeoPoint back_gcj = bd09_to_gcj02(bd);
  CHECK_NEAR(back_gcj.latitude_deg, gcj.latitude_deg, 1e-8);
  CHECK_NEAR(back_gcj.longitude_deg, gcj.longitude_deg, 1e-8);

  const GeoPoint bd_direct = wgs84_to_bd09(kBeijing);
  CHECK_NEAR(bd_direct.latitude_deg, bd.latitude_deg, 1e-12);
  CHECK_NEAR(bd_direct.longitude_deg, bd.longitude_deg, 1e-12);
  const GeoPoint wgs_back = bd09_to_wgs84(bd_direct);
  CHECK_NEAR(wgs_back.latitude_deg, kBeijing.latitude_deg, 1e-7);
  CHECK_NEAR(wgs_back.longitude_deg, kBeijing.longitude_deg, 1e-7);
}

TEST_CASE(tiananmen_gcj_reference_value) {
  // Widely used reference point: WGS-84 (39.9087, 116.3975) -> GCJ-02 ~ (39.9101, 116.4038)
  const GeoPoint wgs{39.9087, 116.3975, 0.0};
  const GeoPoint gcj = wgs84_to_gcj02(wgs);
  CHECK_NEAR(gcj.latitude_deg, 39.91010, 0.0005);
  CHECK_NEAR(gcj.longitude_deg, 116.40379, 0.0005);
}
