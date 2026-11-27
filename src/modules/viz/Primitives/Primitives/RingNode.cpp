#include "RingNode.hpp"
#include <osgManipulator/Dragger>


namespace osgviz {

    namespace
    {
        /**
         * @brief a flat ring (annulus) in the plane at z, facing up (+z) or down (-z)
         * @details after createDiskGeometry() of osgManipulator/RotateCylinderDragger.cpp, which osg does not
         *          export; that one makes every disk face down, so the top of a ring was lit from below (black)
         */
        osg::Geometry* createDiskGeometry(float radius, float offset, float z, unsigned int numSegments, bool facingUp)
        {
            const float angleDelta = 2.0f*osg::PI/float(numSegments);
            const unsigned int numPoints = (numSegments+1) * 2;
            osg::Vec3Array* vertexArray = new osg::Vec3Array(numPoints);
            unsigned int p = 0;
            for(unsigned int i = 0; i < numSegments; ++i)
            {
                const float angle = angleDelta * i;
                const float c = cosf(angle);
                const float s = sinf(angle);
                const osg::Vec3 outer(radius*c, radius*s, z);
                const osg::Vec3 inner((radius-offset)*c, (radius-offset)*s, z);
                // outer before inner winds clockwise seen from +z: the front face looks down
                (*vertexArray)[p++] = facingUp ? inner : outer;
                (*vertexArray)[p++] = facingUp ? outer : inner;
            }
            // close the strip with the first points, no round off errors
            (*vertexArray)[p] = (*vertexArray)[0];
            ++p;
            (*vertexArray)[p] = (*vertexArray)[1];

            osg::Vec3Array* normalArray = new osg::Vec3Array(1);
            (*normalArray)[0].set(0.0f, 0.0f, facingUp ? 1.0f : -1.0f);

            osg::Geometry* geometry = new osg::Geometry;
            geometry->setVertexArray(vertexArray);
            geometry->setNormalArray(normalArray, osg::Array::BIND_OVERALL);
            geometry->addPrimitiveSet(new osg::DrawArrays(osg::PrimitiveSet::TRIANGLE_STRIP, 0, vertexArray->size()));
            return geometry;
        }

        /** the wall of a cylinder without top and bottom, facing out of it (outward) or into it */
        osg::ShapeDrawable* createWall(float radius, float height, bool outward)
        {
            osg::TessellationHints* hints = new osg::TessellationHints;
            hints->setCreateTop(false);
            hints->setCreateBottom(false);
            // the back face of a cylinder's wall has inward normals
            hints->setCreateFrontFace(outward);
            hints->setCreateBackFace(!outward);

            osg::Cylinder* cylinder = new osg::Cylinder;
            cylinder->setHeight(height);
            cylinder->setRadius(radius);
            return new osg::ShapeDrawable(cylinder, hints);
        }
    }

    RingNode::RingNode(const float radius, const float height, const float thickness)
    {
        geode = new osg::Geode();

        // outer wall, seen from outside the ring
        geode->addDrawable(createWall(radius, height, true));
        // inner wall, seen from inside the ring
        geode->addDrawable(createWall(radius-thickness, height, false));
        // top
        geode->addDrawable(createDiskGeometry(radius, thickness,  height/2, 100, true));
        // bottom
        geode->addDrawable(createDiskGeometry(radius, thickness, -height/2, 100, false));
        addChild(geode);
    }

    void RingNode::setColor(const osg::Vec4& color)
    {
        osgManipulator::setMaterialColor(color, *geode);
    }

}

