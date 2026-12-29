function [dlat, dlon] = wgs84_to_gcj02(lat, lon)
% WGS84_TO_GCJ02  Algorithm prototype mirroring core/src/coordinates.cpp.
if lon < 72.004 || lon > 137.8347 || lat < 0.8293 || lat > 55.8271
    dlat = lat; dlon = lon; return;
end
x = lon - 105.0; y = lat - 35.0;
dl_temp = -100.0 + 2.0*x + 3.0*y + 0.2*y*y + 0.1*x*y + 0.2*sqrt(abs(x));
dl_temp = dl_temp + (20.0*sin(6.0*x*pi) + 20.0*sin(2.0*x*pi))*2.0/3.0;
dl_temp = dl_temp + (20.0*sin(y*pi) + 40.0*sin(y/3.0*pi))*2.0/3.0;
dl_temp = dl_temp + (160.0*sin(y/12.0*pi) + 320.0*sin(y*pi/30.0))*2.0/3.0;
dn_temp = 300.0 + x + 2.0*y + 0.1*x*x + 0.1*x*y + 0.1*sqrt(abs(x));
dn_temp = dn_temp + (20.0*sin(6.0*x*pi) + 20.0*sin(2.0*x*pi))*2.0/3.0;
dn_temp = dn_temp + (20.0*sin(x*pi) + 40.0*sin(x/3.0*pi))*2.0/3.0;
dn_temp = dn_temp + (150.0*sin(x/12.0*pi) + 300.0*sin(x/30.0*pi))*2.0/3.0;
radlat = lat / 180.0 * pi;
magic = sin(radlat); magic = 1.0 - 0.00669342162296594323 * magic * magic;
sqrtmagic = sqrt(magic);
dlat = lat + (dl_temp * 180.0) / ((6378245.0*(1.0-0.00669342162296594323))/(magic*sqrtmagic)*pi);
dlon = lon + (dn_temp * 180.0) / (6378245.0/sqrtmagic*cos(radlat)*pi);
end