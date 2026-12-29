function [x, P] = kalman_cv_update(x, P, z, R, dt, q)
% KALMAN_CV_UPDATE  One predict+update cycle of the 2D constant-velocity model.
% State x = [px; py; vx; vy], P 4x4, z 2x1 measurement, R 2x2, q accel PSD.
F = [1 0 dt 0; 0 1 0 dt; 0 0 1 0; 0 0 0 1];
dt2 = dt*dt; dt3 = dt2*dt; dt4 = dt2*dt2;
Q = q * [dt4/4 0 dt3/2 0; 0 dt4/4 0 dt3/2; dt3/2 0 dt2 0; 0 dt3/2 0 dt2];
H = [1 0 0 0; 0 1 0 0];
x = F * x;
P = F * P * F' + Q;
y = z - H * x;
S = H * P * H' + R;
K = P * H' / S;
x = x + K * y;
I = eye(4);
P = (I - K*H) * P * (I - K*H)' + K * R * K'; % Joseph form
P = (P + P') / 2;
end