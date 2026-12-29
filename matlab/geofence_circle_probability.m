function p = geofence_circle_probability(sdf_m, sigma_m)
% GEOFENCE_CIRCLE_PROBABILITY  Probability inside given signed distance and 1-sigma accuracy.
sigma = max(sigma_m, 1e-3);
p = 0.5 * (1.0 + erf(sdf_m ./ (sigma * sqrt(2.0))));
p = min(max(p, 0.0), 1.0);
end