#ifndef GUI_OSGVIZ_OSGVIZ_MODULES_MANIPULATION_CLICK_HANDLER_BOX_SELECTION_DRAGGER_H
#define GUI_OSGVIZ_OSGVIZ_MODULES_MANIPULATION_CLICK_HANDLER_BOX_SELECTION_DRAGGER_H

#include <osgManipulator/Dragger>
#include <boost/signals2.hpp>
#include <vector>

namespace osg
{
    class Geode;
    class Material;
}

namespace osgManipulator
{
    class RotateCylinderDragger;
    class TranslatePlaneDragger;
}

namespace osgviz
{
    /**
     * @brief A box to select a region: moved, turned and resized with the mouse.
     * @details Looks like TranslateRotateDragger, with a knob on each face to resize the box:
     * - a face (left button) moves the box in the plane of the face, middle button along its normal,
     * - a ring turns it around its center (red x, green y, blue z),
     * - a knob moves its face along its normal, the opposite face stays.
     *
     * The matrix of the dragger is the pose of the box center (rotation and translation, never a scale),
     * the box spans -size/2..size/2 in its coordinates. It moves and resizes itself, so it handles events
     * from construction on; boxChanged reports every change made with the mouse (not those of setBox()).
     *
     * The selected region is the box or a shape that fills it (setSelectionShape()), drawn transparent inside
     * the box (setShapeColor(), setShapeTransparency()); contains() tells whether a point is in it.
     * Only the rings that change the region are shown: none for a sphere, none around the axis of a shape that
     * is round about it (cylinder, capsule, cone with equal x and y edges, ellipsoid with two equal edges).
     *
     * Usage:
     * @code
     * osg::ref_ptr<osgviz::BoxSelectionDragger> box = new osgviz::BoxSelectionDragger();
     * box->setupDefaultGeometry();
     * box->setBox(center, orientation, size);
     * box->boxChanged.connect([](const osgviz::BoxSelectionDragger& b, bool finished) { ... b.getSize() ... });
     * group->addChild(box);   // in a osgviz::NullClickObject if clicks must not reach the objects above
     * @endcode
     */
    class BoxSelectionDragger : public osgManipulator::CompositeDragger
    {
    public:
        META_OSGMANIPULATOR_Object(osgviz, BoxSelectionDragger);
        BoxSelectionDragger();

        /** Setup default geometry for dragger. */
        void setupDefaultGeometry();

        /**
         * @brief sets the box without reporting it through boxChanged
         * @param center center of the box in the coordinates of the parent node
         * @param orientation orientation of the box in the coordinates of the parent node
         * @param size edge lengths along the axes of the box, at least the minimum size; for a SPHERE the
         *             box becomes the cube of the shortest of them
         */
        void setBox(const osg::Vec3d& center, const osg::Quat& orientation, const osg::Vec3d& size);

        osg::Vec3d getCenter() const;
        osg::Quat getOrientation() const;
        const osg::Vec3d& getSize() const { return size; }

        /** @brief smallest edge length the knobs leave and setBox() takes (default 0.01) */
        void setMinimumSize(const double& value);
        double getMinimumSize() const { return minimumSize; }

        /**
         * @brief the region selected within the box, in box coordinates (half edges h = size/2)
         * @details Cylinder, capsule and cone are along the box's z axis; the shapes are stretched to the box
         *          (an elliptic cross-section if x and y differ), but the sphere, which stays round.
         */
        enum SelectionShape
        {
            BOX,        ///< the box itself (nothing drawn inside)
            SPHERE,     ///< sphere filling the box, which is kept a cube (a knob resizes all edges alike)
            ELLIPSOID,  ///< ellipsoid touching all six faces
            CYLINDER,   ///< from the -z to the +z face, cross-section the ellipse touching the x and y faces
            CAPSULE,    ///< cylinder with half ellipsoids as ends, each as deep as half the shortest edge
            CONE        ///< base on the -z face (the ellipse touching the x and y faces), apex at the +z face's center
        };

        /** @brief sets the shape; SPHERE shrinks the box to the cube of its shortest edge (same center, not reported) */
        void setSelectionShape(const SelectionShape& shape);
        SelectionShape getSelectionShape() const { return selectionShape; }

        /** @brief color of the drawn shape, the alpha is its opacity (see setShapeTransparency()) */
        void setShapeColor(const osg::Vec4& color);
        const osg::Vec4& getShapeColor() const { return shapeColor; }

        /** @brief 0 opaque .. 1 invisible: sets the alpha of the shape color to 1 - transparency */
        void setShapeTransparency(const double& transparency);
        double getShapeTransparency() const { return 1.0 - shapeColor.a(); }

        /** @brief whether a point (coordinates of the parent node) is in the selected region, borders included */
        bool contains(const osg::Vec3d& point) const;

        /**
         * @brief whether a point in box coordinates (center at the origin) is in the region of a shape filling a
         *        box of this size, borders included: contains() without a dragger
         */
        static bool containsInBox(const SelectionShape& shape, const osg::Vec3d& size, const osg::Vec3d& local);

        /** @brief true from pressing a part of the box until boxChanged(finished = true) returned */
        bool isDragging() const { return dragging; }

        /**
         * @brief emitted while the box is dragged (finished false) and once when the button is released
         *        (finished true, only if the box was changed)
         */
        boost::signals2::signal<void (const BoxSelectionDragger& box, bool finished)> boxChanged;

        /** picks like Dragger::handle(), but a knob or ring seen through a face is taken before the face */
        bool handle(const osgGA::GUIEventAdapter& ea, osgGA::GUIActionAdapter& aa) override;
        bool handle(const osgManipulator::PointerInfo& pi, const osgGA::GUIEventAdapter& ea, osgGA::GUIActionAdapter& aa) override;

        /** moves or resizes the box by the commands of its parts instead of transforming itself */
        bool receive(const osgManipulator::MotionCommand& command) override;

    protected:
        virtual ~BoxSelectionDragger();

    private:
        class ResizeHandle;

        /** places faces, knobs, rings and axes for the current size */
        void layout();

        /** whether pose and size are the current ones up to rounding */
        bool isSameBox(const osg::Matrixd& pose, const osg::Vec3d& otherSize) const;

        /** scales the drawn shape to the box, rebuilds its geometry when the kind or proportions change */
        void updateShape();

        /** the box size the shape needs: a cube (of the shortest edge) for the sphere, else unchanged */
        osg::Vec3d fittingSize(const osg::Vec3d& boxSize) const;

        /** whether turning about this axis of the box changes the selected region (else its ring is hidden) */
        bool turnChangesSelection(const int& axis) const;

        std::vector<osg::ref_ptr<osgManipulator::TranslatePlaneDragger> > faces;   // +x, -x, +y, -y, +z, -z
        std::vector<osg::ref_ptr<ResizeHandle> > handles;                           // same order as faces
        std::vector<osg::ref_ptr<osgManipulator::RotateCylinderDragger> > rings;   // x, y, z
        osg::ref_ptr<osg::MatrixTransform> axes;

        osg::Vec3d size;
        double minimumSize;

        // the selected region
        SelectionShape selectionShape;
        osg::Vec4 shapeColor;
        osg::ref_ptr<osg::MatrixTransform> shapeTransform;   // scales the unit shape to the box
        osg::ref_ptr<osg::Geode> shapeGeode;
        osg::ref_ptr<osg::Material> shapeMaterial;
        SelectionShape builtShape;     // what shapeGeode holds
        double builtCapsuleLength;     // proportion of the capsule it holds

        // state of a drag
        int activeFace;   // face whose knob is dragged, -1 for moving or turning
        bool dragging;
        bool moved;
        osg::Matrixd startPose;
        osg::Vec3d startSize;
        osg::Matrixd startLocalToWorld, startWorldToLocal;
    };
}

#endif
