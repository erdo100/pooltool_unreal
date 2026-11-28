// Owner: C4 (cue and cue collision). See Public/Cue/PtCueGeometry.h for what is ported.

#include "Cue/PtCueGeometry.h"

#include "Core/PtProtocol.h"

#include <algorithm>
#include <cmath>

namespace PtCue
{
	using PoolToolCore::PtVector;

	namespace
	{
		constexpr double Pi = 3.14159265358979323846;

		double Radians(double Degrees)
		{
			return Degrees * Pi / 180.0;
		}

		double Degrees(double Radians)
		{
			return Radians * 180.0 / Pi;
		}

		PtVector Sub(const PtVector& A, const PtVector& B)
		{
			return {A.X - B.X, A.Y - B.Y, A.Z - B.Z};
		}

		PtVector Add(const PtVector& A, const PtVector& B)
		{
			return {A.X + B.X, A.Y + B.Y, A.Z + B.Z};
		}

		PtVector Scale(const PtVector& A, double S)
		{
			return {A.X * S, A.Y * S, A.Z * S};
		}

		double Dot(const PtVector& A, const PtVector& B)
		{
			return A.X * B.X + A.Y * B.Y + A.Z * B.Z;
		}

		double Length(const PtVector& A)
		{
			return std::sqrt(Dot(A, A));
		}

		/** A / |A|, the zero vector if A has no length. */
		PtVector Unit(const PtVector& A)
		{
			const double L = Length(A);
			return L > 0.0 ? Scale(A, 1.0 / L) : PtVector{};
		}

		/** pooltool's CueAvoid.process_cushion_collision for a flat segment crossing a plane at P. */
		double CushionAngle(const FAvoidQuery& Query, const FCushionPlane& Plane, const PtVector& Tip, const PtVector& P)
		{
			const double ModelX = Query.BallRadius; // cue_stick_model.getX()

			// The desired point where the cue contacts the plane, excluding its width.
			const PtVector D{P.X, P.Y, Plane.NoseHeight};

			// Centre of aim: the tip pushed one ball radius away from the contact point.
			const PtVector U = Scale(Unit(Sub(Tip, P)), ModelX);
			const PtVector F = Add(Tip, U);

			double MinTheta = std::atan2(D.Z - F.Z, std::hypot(D.X - F.X, D.Y - F.Y));

			// Correct for the cue's own radius where it meets the plane.
			const double ToTip = Length(Sub(D, Tip));
			const double CueRadius = Query.Specs.ShaftRadiusAtTip +
				(Query.Specs.ShaftRadiusAtButt - Query.Specs.ShaftRadiusAtTip) / Query.Specs.ModelLength * ToTip;
			MinTheta += std::atan2(CueRadius, ToTip);
			return std::max(0.0, Degrees(MinTheta));
		}

		/**
		 * Where a segment at constant height starting at Tip along the horizontal unit
		 * vector (Dx, Dy) first enters the capsule that stands for Ball, with the capsule's
		 * outward normal there. False if it does not (or only behind the tip).
		 */
		bool EnterCapsule(const FAvoidQuery& Query, const FBlockingBall& Ball, const PtVector& Tip, double Dx, double Dy,
			PtVector& OutPoint, PtVector& OutNormal)
		{
			const double R = Ball.Radius;
			const double CapsuleRadius = Query.Specs.ShaftRadiusAtTip + R;
			const double DZ = Tip.Z - Ball.Centre.Z;
			const double Over = std::abs(DZ) - R; // beyond the cylinder, on a spherical end
			double CrossSection = CapsuleRadius;
			double EndZ = 0.0; // z of the centre of the sphere whose surface is hit, relative to the segment
			if (Over > 0.0)
			{
				if (Over >= CapsuleRadius)
				{
					return false;
				}
				CrossSection = std::sqrt(CapsuleRadius * CapsuleRadius - Over * Over);
				EndZ = DZ > 0.0 ? R : -R;
			}

			const double Wx = Tip.X - Ball.Centre.X;
			const double Wy = Tip.Y - Ball.Centre.Y;
			const double B = Wx * Dx + Wy * Dy;
			const double C = Wx * Wx + Wy * Wy - CrossSection * CrossSection;
			const double Disc = B * B - C;
			if (Disc < 0.0)
			{
				return false;
			}
			const double Root = std::sqrt(Disc);
			const double T1 = -B - Root;
			const double T2 = -B + Root;
			if (T2 < 0.0 || T1 > Query.Specs.ModelLength)
			{
				return false;
			}
			const double T = std::max(T1, 0.0);
			OutPoint = {Tip.X + T * Dx, Tip.Y + T * Dy, Tip.Z};
			const double Nx = OutPoint.X - Ball.Centre.X;
			const double Ny = OutPoint.Y - Ball.Centre.Y;
			const double Nz = (Over > 0.0) ? (DZ - EndZ) : 0.0;
			OutNormal = Unit({Nx, Ny, Nz});
			return true;
		}

		/** pooltool's CueAvoid.process_ball_collision. */
		double BallAngle(const FAvoidQuery& Query, const FBlockingBall& Ball, const PtVector& Entry, const PtVector& Normal)
		{
			const double ShaftRadius = Query.Specs.ShaftRadiusAtTip;
			const double Phi = Radians(Query.PhiDegrees);
			const double CosPhi = std::cos(Phi);
			const double SinPhi = std::sin(Phi);

			// Radius of the transect of the blocking ball.
			const double CosGamma = std::clamp(Normal.X * CosPhi + Normal.Y * SinPhi, -1.0, 1.0);
			const double AB = (Ball.Radius + ShaftRadius) * CosGamma;

			// Centre of the blocking ball's transect.
			const double Ax = Entry.X - (AB + ShaftRadius) * CosPhi;
			const double Ay = Entry.Y - (AB + ShaftRadius) * SinPhi;
			const double Az = Ball.Radius;

			// Centre of aim (the side offset of the contact point), levelled to the ball's height.
			const double AxR = Query.A * (1.0 + Query.Specs.TipRadius / Query.BallRadius) * Query.BallRadius;
			const double Cx = Query.BallCentre.X - AxR * SinPhi;
			const double Cy = Query.BallCentre.Y + AxR * CosPhi;
			const double Cz = Query.BallCentre.Z;

			const double AC = std::sqrt((Ax - Cx) * (Ax - Cx) + (Ay - Cy) * (Ay - Cy) + (Az - Cz) * (Az - Cz));
			if (!(AC > AB) || !(AC > 0.0))
			{
				return 0.0;
			}
			const double BC = std::sqrt(AC * AC - AB * AB);
			const double MinThetaNoEnglish = std::asin(AB / AC);

			// Cue tip point, no top/bottom english.
			const double M = Query.BallRadius; // cue_stick_model.getX()
			const PtVector U = Unit({-CosPhi, -SinPhi, std::sin(MinThetaNoEnglish)});
			const PtVector E{Cx + M * U.X, Cy + M * U.Y, Cz + M * U.Z};

			// Point where the cue contacts the blocking ball, no top/bottom english.
			const PtVector B{Cx + BC * U.X, Cy + BC * U.Y, Cz + BC * U.Z};

			// Extra angle due to top/bottom english.
			const double BE = Length(Sub(B, E));
			const double BxR = Query.B * (1.0 + Query.Specs.TipRadius / Query.BallRadius) * Query.BallRadius;
			double Beta = -std::atan2(BxR, BE);
			if (Beta < 0.0)
			{
				const double Ratio = std::exp(BxR / BE);
				Beta += Radians(10.0) * (Ratio * Ratio - 1.0);
			}
			return std::max(0.0, Degrees(MinThetaNoEnglish + Beta));
		}
	}

	FCueSpecs PoolSpecs()
	{
		FCueSpecs Specs;
		Specs.TipRadius = 0.0106045;
		Specs.ShaftRadiusAtTip = 0.0065;
		Specs.ShaftRadiusAtButt = 0.02;
		// Extent of pooltool/models/cue/cue/cue.glb along the cue (accessor bounds).
		Specs.ModelLength = 1.8113078;
		return Specs;
	}

	FCueSpecs SnookerSpecs()
	{
		FCueSpecs Specs;
		Specs.TipRadius = 0.0106045;
		Specs.ShaftRadiusAtTip = 0.0049;
		Specs.ShaftRadiusAtButt = 0.0124;
		// Extent of pooltool/models/cue/cue_snooker/cue.glb along the cue.
		Specs.ModelLength = 1.4707731;
		Specs.bSnooker = true;
		return Specs;
	}

	FCueSpecs SpecsForTableType(const FString& TableType)
	{
		return TableType == TEXT("SNOOKER") ? SnookerSpecs() : PoolSpecs();
	}

	FCuePose ComputePose(const PtVector& BallCentre, double BallRadius, double PhiDegrees, double ThetaDegrees, double A,
		double B, const FCueSpecs& Specs, double StrokeOffset)
	{
		const double Factor = 1.0 + Specs.TipRadius / BallRadius;
		const double Theta = Radians(ThetaDegrees);
		const double Heading = Radians(PhiDegrees + 180.0);
		const double CosT = std::cos(Theta);
		const double SinT = std::sin(Theta);
		const double CosH = std::cos(Heading);
		const double SinH = std::sin(Heading);

		// Rotate a vector given in the stick's frame: roll by -theta about y, then heading about z.
		const auto ToWorld = [&](double X, double Y, double Z) -> PtVector
		{
			const double Xr = X * CosT - Z * SinT;
			const double Zr = X * SinT + Z * CosT;
			return {Xr * CosH - Y * SinH, Xr * SinH + Y * CosH, Zr};
		};

		FCuePose Pose;
		const PtVector Offset = ToWorld(StrokeOffset + BallRadius, -A * Factor * BallRadius, B * Factor * BallRadius);
		Pose.Tip = Add(BallCentre, Offset);
		Pose.Axis = ToWorld(1.0, 0.0, 0.0);
		Pose.Up = ToWorld(0.0, 0.0, 1.0);
		Pose.Butt = Add(Pose.Tip, Scale(Pose.Axis, Specs.ModelLength));
		return Pose;
	}

	FCushionPlane MakeCushionPlane(const FString& Id, const PtVector& P1, const PtVector& P2, double CentreX, double CentreY)
	{
		FCushionPlane Plane;
		Plane.Id = Id;
		Plane.X = P1.X;
		Plane.Y = P1.Y;
		Plane.NoseHeight = P1.Z;
		double Nx = -(P2.Y - P1.Y);
		double Ny = P2.X - P1.X;
		const double Norm = std::hypot(Nx, Ny);
		if (Norm > 0.0)
		{
			Nx /= Norm;
			Ny /= Norm;
		}
		// Toward the table's centre.
		if ((CentreX - P1.X) * Nx + (CentreY - P1.Y) * Ny < 0.0)
		{
			Nx = -Nx;
			Ny = -Ny;
		}
		Plane.NormalX = Nx;
		Plane.NormalY = Ny;
		return Plane;
	}

	TArray<FCushionPlane> CushionPlanes(const FPtTableGeometry& Geometry)
	{
		static const TCHAR* const Ids[] = {TEXT("3"), TEXT("9"), TEXT("12"), TEXT("18")};
		TArray<FCushionPlane> Planes;
		for (const TCHAR* Id : Ids)
		{
			const FPtLinearCushion* Cushion = Geometry.Cushions.Linear.FindByPredicate([Id](const FPtLinearCushion& C) { return C.Id == Id; });
			if (Cushion != nullptr)
			{
				Planes.Add(MakeCushionPlane(Cushion->Id, Cushion->P1, Cushion->P2, 0.5 * Geometry.W, 0.5 * Geometry.L));
			}
		}
		return Planes;
	}

	double MinimumElevation(const FAvoidQuery& Query)
	{
		const FCuePose Pose = ComputePose(Query.BallCentre, Query.BallRadius, Query.PhiDegrees, Query.ThetaDegrees, Query.A,
			Query.B, Query.Specs, 0.0);

		// CueAvoid lays the collision segment flat: it starts at the (elevated) tip and runs
		// horizontally away from the aim.
		const double Heading = Radians(Query.PhiDegrees + 180.0);
		const double Dx = std::cos(Heading);
		const double Dy = std::sin(Heading);
		const double SegmentLength = Query.Specs.ModelLength;

		double Result = 0.0;

		for (const FCushionPlane& Plane : Query.Cushions)
		{
			const double Denominator = Dx * Plane.NormalX + Dy * Plane.NormalY;
			if (std::abs(Denominator) < 1e-12)
			{
				continue; // parallel to the plane
			}
			const double T = ((Plane.X - Pose.Tip.X) * Plane.NormalX + (Plane.Y - Pose.Tip.Y) * Plane.NormalY) / Denominator;
			if (T < 0.0 || T > SegmentLength)
			{
				continue;
			}
			const PtVector P{Pose.Tip.X + T * Dx, Pose.Tip.Y + T * Dy, Pose.Tip.Z};
			Result = std::max(Result, CushionAngle(Query, Plane, Pose.Tip, P));
		}

		for (const FBlockingBall& Ball : Query.Others)
		{
			PtVector Entry;
			PtVector Normal;
			if (EnterCapsule(Query, Ball, Pose.Tip, Dx, Dy, Entry, Normal))
			{
				const double Angle = BallAngle(Query, Ball, Entry, Normal);
				if (std::isfinite(Angle))
				{
					Result = std::max(Result, Angle);
				}
			}
		}
		return Result;
	}
}
