#pragma once
#include <osg/Shape>
#include <osg/ShapeDrawable>

#include "../../../../Object.h"

namespace osgviz {

    /**
     * @brief a ring around the z axis: a short tube (height along z) with a wall of the given thickness
     * @details used as the handle of rotation draggers; each surface faces outward, so it is lit from where it is seen
     */
    class RingNode : public osgviz::Object{
    public:
        RingNode(const float radius, const float height, const float thickness);

        void setColor(const osg::Vec4& color);


    private:
        osg::ref_ptr<osg::Geode> geode;
    };

}

