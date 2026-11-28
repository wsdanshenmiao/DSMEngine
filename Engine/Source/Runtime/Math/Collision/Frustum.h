#pragma once
#ifndef __FRUSTUM_H__
#define __FRUSTUM_H__

#include "Runtime/Math/Collision/BoundingBox.h"
#include "Runtime/Math/Collision/BoundingPlane.h"
#include "Runtime/Math/Collision/BoundingSphere.h"

namespace DSM::Math {
    class Frustum 
    {
    public:
        enum CornerID
        {
            NearTopLeft = 0,
            NearTopRight = 1,
            NearBottomRight = 2,
            NearBottomLeft = 3,
            FarTopLeft = 4,
            FarTopRight = 5,
            FarBottomRight = 6,
            FarBottomLeft = 7,
            CornerCount = 8
        };

        enum PlaneID
        {
            NearPlane = 0,
            FarPlane = 1,
            RightPlane = 2,
            LeftPlane = 3,
            TopPlane = 4,
            BottomPlane = 5,
            PlaneCount = 6
        };

    public:
        Frustum() noexcept
            : m_Origin({0.0f, 0.0f, 0.0f})
            , m_Orientation()
            , m_RightSlope(1.0f)
            , m_LeftSlope(-1.0f)
            , m_TopSlope(1.0f)
            , m_BottomSlope(-1.0f)
            , m_NearPlane(0.0f)
            , m_FarPlane(1.0f) {}
        Frustum(const Matrix4& projection) noexcept
        {
            // Corners of the projection frustum in NDC space.
            static Vector4 NDCPoints[6] = {
                {  1.0f,  0.0f, 1.0f, 1.0f },   // right (at far plane)
                { -1.0f,  0.0f, 1.0f, 1.0f },   // left
                {  0.0f,  1.0f, 1.0f, 1.0f },   // top
                {  0.0f, -1.0f, 1.0f, 1.0f },   // bottom

                { 0.0f, 0.0f, 0.0f, 1.0f },     // near
                { 0.0f, 0.0f, 1.0f, 1.0f }      // far
            };

            Matrix4 matInverse = Matrix4::Inverse(projection);

            // Compute the frustum corners in world space.
            Vector4 Points[6];

            for (size_t i = 0; i < 6; ++i)
            {
                // Transform point.
                Points[i] = NDCPoints[i] * matInverse;
            }

            m_Origin = Vector3{0.0f, 0.0f, 0.0f};
            m_Orientation = Quaternion{};

            // Compute the slopes.
            Points[0] = Points[0] / Vector4(Points[0].Get(2));
            Points[1] = Points[1] / Vector4(Points[1].Get(2));
            Points[2] = Points[2] / Vector4(Points[2].Get(2));
            Points[3] = Points[3] / Vector4(Points[3].Get(2));

            m_RightSlope = Points[0].Get(0);
            m_LeftSlope = Points[1].Get(0);
            m_TopSlope = Points[2].Get(1);
            m_BottomSlope = Points[3].Get(1);

            // Compute near and far.
            Points[4] = Points[4] / Vector4(Points[4].Get(3));
            Points[5] = Points[5] / Vector4(Points[5].Get(3));

            m_NearPlane = Points[4].Get(2);
            m_FarPlane = Points[5].Get(2);
        }
        Frustum(const Vector4& origin, const Quaternion& orientation,
            float rightSlope, float leftSlope,
            float topSlope, float bottomSlope,
            float nearPlane, float farPlane) noexcept
            : m_Origin(origin)
            , m_Orientation(orientation)
            , m_RightSlope(rightSlope)
            , m_LeftSlope(leftSlope)
            , m_TopSlope(topSlope)
            , m_BottomSlope(bottomSlope)
            , m_NearPlane(nearPlane)
            , m_FarPlane(farPlane) {}

        float GetNearPlane() const noexcept { return m_NearPlane; }
        float GetFarPlane() const noexcept { return m_FarPlane; }
        float SetNearPlane(float nearPlane) noexcept { return m_NearPlane = nearPlane; }
        float SetFarPlane(float farPlane) noexcept { return m_FarPlane = farPlane; }

        Vector3 GetCorner( CornerID id ) const
        {
            Vector3 corner{};
            switch (id) {
            case NearTopLeft:
                corner = Vector3{ m_LeftSlope, m_TopSlope, 1 } * m_NearPlane; break;
            case NearTopRight:
                corner = Vector3{ m_RightSlope, m_TopSlope, 1 } * m_NearPlane; break;
            case NearBottomLeft:
                corner = Vector3{ m_RightSlope, m_BottomSlope, 1 } * m_NearPlane; break;
            case NearBottomRight:
                corner = Vector3{ m_LeftSlope, m_BottomSlope, 1 } * m_NearPlane; break;
            case FarTopLeft:
                corner = Vector3{ m_LeftSlope, m_TopSlope, 1 } * m_FarPlane; break;
            case FarTopRight:
                corner = Vector3{ m_RightSlope, m_TopSlope, 1 } * m_FarPlane; break;
            case FarBottomLeft:
                corner = Vector3{ m_RightSlope, m_BottomSlope, 1 } * m_FarPlane; break;
            case FarBottomRight:
                corner = Vector3{ m_LeftSlope, m_BottomSlope, 1 } * m_FarPlane; break;
            default:
                assert(!"Invalid frustum corner ID");
                break;
            }

            // 先旋转后平移
            corner = m_Orientation * corner;
            return corner + m_Origin;
        }

        std::array<Vector3, CornerCount> GetCorners() const
        {
            std::array<Vector3, CornerCount> corners;
            for (size_t i = 0; i < corners.size(); i++)
            {
                corners[i] = GetCorner(static_cast<CornerID>(i));
            }
            return corners;
        }

        BoundingPlane GetPlane( PlaneID id ) const
        {
            Math::Matrix4 matrix = Math::GetLocalToWorld(m_Origin, {1,1,1}, m_Orientation);
            return GetPlane(id, matrix);
        }

        // 6 个平面只依赖 m_Origin / m_Orientation / slopes / near-far，
        // 与包围盒无关。Intersects 一次剔除循环会调用 N 次，原来每次都重算
        // 一遍矩阵与 6 个平面；这里按脏标记缓存，变换后失效。
        const std::array<BoundingPlane, PlaneCount>& GetPlanes() const
        {
            if (m_PlanesDirty) {
                Math::Matrix4 matrix = Math::GetLocalToWorld(m_Origin, {1,1,1}, m_Orientation);
                for (size_t i = 0; i < PlaneCount; i++)
                {
                    m_CachedPlanes[i] = GetPlane(static_cast<PlaneID>(i), matrix);
                }
                m_PlanesDirty = false;
            }
            return m_CachedPlanes;
        }

        bool Intersects(const AxisAlignedBox& box) const noexcept
        {
            const auto& planes = GetPlanes();
            const Vector3 center = box.GetCenter();
            const Vector3 extents = box.GetSize() * 0.5f;

            for(const auto& plane : planes) {
                const Vector3 normal = plane.GetNormal();
                const float centerDistance = plane.GetDistanceFromPoint(center);
                const float projectedRadius =
                    extents.Get(0) * std::abs(normal.Get(0)) +
                    extents.Get(1) * std::abs(normal.Get(1)) +
                    extents.Get(2) * std::abs(normal.Get(2));

                // If even the most positive point is outside this plane, the box is outside.
                if(centerDistance + projectedRadius < 0.f)
                    return false;
            }
            return true;
        }

        bool Intersects(const OrientedBox& box) const noexcept
        {
            Vector3 boxSize = box.GetSize() * 0.5f;
            const auto& planes = GetPlanes();
            for(const auto& plane : planes) {
                int outCount = 0;
                // 检测八个顶点
                for(int j = 0; j < CornerID::CornerCount; j++) {
                    Vector3 dir = boxSize * Vector3{
                        (j & 1) ? 1.f : -1.f,
                        (j & 2) ? 1.f : -1.f,
                        (j & 4) ? 1.f : -1.f
                    };
                    Vector3 corner = box.GetCenter() + box.GetOrientation() * dir;
                    if(plane.GetDistanceFromPoint(corner) < 0.f)
                        ++outCount;
                }
                if(outCount == CornerID::CornerCount)
                    return false;
            }
            return true;
        }

        bool Intersects(const BoundingSphere& sphere) const noexcept
        {
            float radius = sphere.GetRadius();
            const auto& planes = GetPlanes();
            for(const auto& plane : planes) {
                if(plane.GetDistanceFromPoint(sphere.GetCenter()) + radius < 0.f)
                    return false;
            }
            return true;
        }

        Frustum& operator*=(const Transform& transform) noexcept { return operator*=(transform.GetLocalToWorld()); }

        Frustum& operator*=(const Matrix4& viewMat) noexcept
        {
            m_Origin = Vector3{Vector4{m_Origin, 1.0f} * viewMat};
            m_Orientation = m_Orientation * Quaternion{viewMat};

            Vector3 dX = Vector3::Dot(Vector3{viewMat.Get(0)}, Vector3{viewMat.Get(0)});
            Vector3 dY = Vector3::Dot(Vector3{viewMat.Get(1)}, Vector3{viewMat.Get(1)});
            Vector3 dZ = Vector3::Dot(Vector3{viewMat.Get(2)}, Vector3{viewMat.Get(2)});

            Vector3 d = Vector3::Max(dX, Vector3::Max(dY, dZ));
            float scaleF = std::sqrt(d.Get(0));
            m_NearPlane *= scaleF;
            m_FarPlane *= scaleF;

            m_PlanesDirty = true;
            return *this;
        }


    private:
        BoundingPlane GetPlane(PlaneID id, const Matrix4& matrix) const
        {
            BoundingPlane plane{};
            switch (id) {
            case NearPlane:
                plane = BoundingPlane{Vector3{0.0f, 0.0f, 1.0f}, -m_NearPlane}; break;
            case FarPlane:
                plane = BoundingPlane{Vector3{0.0f, 0.0f, -1.0f}, m_FarPlane}; break;
            case RightPlane:
                plane = BoundingPlane{Vector3{-1.0f, 0.0f, m_RightSlope}, 0.0f}; break;
            case LeftPlane:
                plane = BoundingPlane{Vector3{1.0f, 0.0f, -m_LeftSlope}, 0.0f}; break;
            case TopPlane:
                plane = BoundingPlane{Vector3{0.0f, -1.0f, m_TopSlope}, 0.0f}; break;
            case BottomPlane:
                plane = BoundingPlane{Vector3{0.0f, 1.0f, -m_BottomSlope}, 0.0f}; break;
            default:
                assert(!"Invalid frustum plane ID");
                break;
            }

            return plane * matrix;
        }

    private:
        Vector3 m_Origin;
        Quaternion m_Orientation;

        float m_RightSlope;
        float m_LeftSlope;
        float m_TopSlope;
        float m_BottomSlope;
        float m_NearPlane;
        float m_FarPlane;

        // 缓存的 6 个平面。所有改写几何参数的入口都必须置 m_PlanesDirty，
        // 目前只有构造函数（默认 true）与 operator*=（显式置 true）。
        mutable std::array<BoundingPlane, PlaneCount> m_CachedPlanes{};
        mutable bool m_PlanesDirty = true;
    };

    inline Frustum operator*(Frustum frustum, const Transform& transform) noexcept { return frustum *= transform; }
    inline Frustum operator*(Frustum frustum, const Matrix4& matrix) noexcept { return frustum *= matrix; }


} // namespace DSM::Math


#endif // !__FRUSTUM_H__