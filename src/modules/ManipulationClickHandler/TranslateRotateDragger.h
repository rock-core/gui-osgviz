#ifndef GUI_OSGVIZ_OSGVIZ_MODULES_MANIPULATION_CLICK_HANDLER_TRANSLATE_ROTATE_DRAGGER_H_
#define GUI_OSGVIZ_OSGVIZ_MODULES_MANIPULATION_CLICK_HANDLER_TRANSLATE_ROTATE_DRAGGER_H_

#include <osgManipulator/Dragger>
#include <osgManipulator/Export>

namespace osgManipulator
{
    class RotateCylinderDragger;
    class TranslatePlaneDragger;
}

namespace osgviz
{
    /**
     * A dragger that moves and turns an object: 6 planes, the faces of a unit box around the object, move it
     * in their plane (middle button: along their normal), 3 rings turn it around its x (red), y (green) and
     * z (blue) axis.
     */
    class TranslateRotateDragger : public osgManipulator::CompositeDragger
    {
    public:
        META_OSGMANIPULATOR_Object(osgManipulator, TranslateRotateDragger);
        TranslateRotateDragger();

        /** Setup default geometry for dragger. */
        void setupDefaultGeometry();

        /**resets the position relative to the origin/object to default */
        void resetPosition();

        virtual ~TranslateRotateDragger();

    private:

        /** initializes the default geometry of @p dragger.
        *  This method exists because RotateCylinderDragger::setupDefaultGeometry()
        *  does not have any parameters to adjust the thickness etc. of the dragger*/
        void setupCylinderDefaultGeometry(osgManipulator::RotateCylinderDragger* dragger) const;

        std::vector<osg::ref_ptr<osgManipulator::RotateCylinderDragger> > rotateDraggers;   // x, y, z
        std::vector<osg::ref_ptr<osgManipulator::TranslatePlaneDragger> > planeDraggers;   // +y, -y, -z, +z, -x, +x
    };
}

#endif
