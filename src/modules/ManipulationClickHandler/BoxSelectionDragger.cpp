#include "BoxSelectionDragger.h"

#include "../../modules/viz/Primitives/Primitives/AxesNode.hpp"
#include "../../modules/viz/Primitives/Primitives/RingNode.hpp"

#include <osg/BlendFunc>
#include <osg/Depth>
#include <osg/Geode>
#include <osg/LightModel>
#include <osg/Material>
#include <osg/MatrixTransform>
#include <osg/ShapeDrawable>
#include <osgManipulator/RotateCylinderDragger>
#include <osgManipulator/Translate1DDragger>
#include <osgManipulator/TranslatePlaneDragger>
#include <osgUtil/LineSegmentIntersector>
#include <osgViewer/View>

#include <algorithm>
#include <cmath>

using namespace osgManipulator;

namespace osgviz
{
    namespace
    {
        // axis and outward direction of face f: +x, -x, +y, -y, +z, -z
        int faceAxis(const int f) { return f / 2; }
        double faceSign(const int f) { return (f % 2 == 0) ? 1.0 : -1.0; }

        /**
         * rotation taking the local axes of a plane dragger (plane in x/z, normal y) to face f:
         * x -> the next axis, y -> the outward normal, z -> x cross y (a rotation, no mirror)
         */
        osg::Matrixd faceRotation(const int f)
        {
            const int a = faceAxis(f);
            const double s = faceSign(f);
            osg::Vec3d u, n, v;
            u[(a + 1) % 3] = 1.0;
            n[a] = s;
            v = u ^ n;
            // rows are the images of the local axes (osg multiplies row vectors)
            return osg::Matrixd(u.x(), u.y(), u.z(), 0.0,
                                n.x(), n.y(), n.z(), 0.0,
                                v.x(), v.y(), v.z(), 0.0,
                                0.0,   0.0,   0.0,   1.0);
        }

        /** extent of face f along the local x and z axes of its plane dragger */
        osg::Vec2d faceExtent(const int f, const osg::Vec3d& size)
        {
            const int a = faceAxis(f);
            return osg::Vec2d(size[(a + 1) % 3], size[(a + 2) % 3]);
        }

        const osg::Vec4 axisColors[3] = {osg::Vec4(1.0f, 0.0f, 0.0f, 1.0f),
                                         osg::Vec4(0.0f, 1.0f, 0.0f, 1.0f),
                                         osg::Vec4(0.0f, 0.0f, 1.0f, 1.0f)};

        /** depth of each end of the capsule: half the shortest edge (an ellipsoid when z is the shortest) */
        double capsuleEndDepth(const osg::Vec3d& size)
        {
            return std::min(size.x(), std::min(size.y(), size.z())) / 2.0;
        }

        /**
         * length of the middle part of the unit capsule (radius 0.5) that becomes the box's capsule when
         * scaled by (size x, size y, 2 * end depth)
         */
        double capsuleLength(const osg::Vec3d& size)
        {
            return std::max(size.z() / (2.0 * capsuleEndDepth(size)) - 1.0, 0.0);
        }
    }

    /**
     * @brief the knob of a face: a 1D dragger along the outward normal that tells the box which face it is
     * @details commands of the parts of a composite dragger reach the box without their sender, so the knob
     *          notes itself in the box when it is pressed
     */
    class BoxSelectionDragger::ResizeHandle : public Translate1DDragger
    {
    public:
        ResizeHandle(BoxSelectionDragger& box, const int face) :
            Translate1DDragger(osg::Vec3d(0.0, 0.0, 0.0), osg::Vec3d(0.0, 1.0, 0.0)), box(box), face(face) {}

        bool handle(const PointerInfo& pi, const osgGA::GUIEventAdapter& ea, osgGA::GUIActionAdapter& aa) override
        {
            if (ea.getEventType() == osgGA::GUIEventAdapter::PUSH && pi.contains(this))
            {
                box.activeFace = face;
            }
            return Translate1DDragger::handle(pi, ea, aa);
        }

        /** a unit cube just outside the face (the knob is scaled with the box) */
        void setupDefaultGeometry()
        {
            osg::ref_ptr<osg::Geode> geode = new osg::Geode();
            geode->addDrawable(new osg::ShapeDrawable(new osg::Box(osg::Vec3(0.0f, 0.5f, 0.0f), 1.0f)));
            addChild(geode);
        }

    private:
        // the box holds the knob, which lives no longer than its parent
        BoxSelectionDragger& box;
        const int face;
    };

    BoxSelectionDragger::BoxSelectionDragger() :
        size(1.0, 1.0, 1.0), minimumSize(0.01),
        selectionShape(BOX), shapeColor(1.0f, 0.65f, 0.0f, 0.3f), builtShape(BOX), builtCapsuleLength(-1.0),
        activeFace(-1), dragging(false), moved(false)
    {
        for (int f = 0; f < 6; ++f)
        {
            faces.push_back(new TranslatePlaneDragger());
            addChild(faces[f].get());
            addDragger(faces[f].get());

            handles.push_back(new ResizeHandle(*this, f));
            handles[f]->setColor(axisColors[faceAxis(f)]);
            addChild(handles[f].get());
            addDragger(handles[f].get());
        }
        for (int r = 0; r < 3; ++r)
        {
            rings.push_back(new RotateCylinderDragger());
            rings[r]->setColor(axisColors[r]);
            addChild(rings[r].get());
            addDragger(rings[r].get());
        }
        axes = new osg::MatrixTransform();
        axes->addChild(osgviz::AxesNode::create());
        addChild(axes);

        // the selected shape: transparent, both sides lit, hides nothing behind it (no depth writes),
        // not picked (handle()); hidden for BOX
        shapeGeode = new osg::Geode();
        shapeTransform = new osg::MatrixTransform();
        shapeTransform->setName("BoxSelectionDragger shape");
        shapeTransform->addChild(shapeGeode);
        osg::StateSet* state = shapeTransform->getOrCreateStateSet();
        state->setMode(GL_BLEND, osg::StateAttribute::ON);
        state->setAttributeAndModes(new osg::BlendFunc(osg::BlendFunc::SRC_ALPHA, osg::BlendFunc::ONE_MINUS_SRC_ALPHA));
        state->setRenderingHint(osg::StateSet::TRANSPARENT_BIN);
        state->setAttributeAndModes(new osg::Depth(osg::Depth::LESS, 0.0, 1.0, false));
        osg::ref_ptr<osg::LightModel> lightModel = new osg::LightModel();
        lightModel->setTwoSided(true);
        state->setAttributeAndModes(lightModel);
        shapeMaterial = new osg::Material();
        shapeMaterial->setColorMode(osg::Material::OFF);
        state->setAttributeAndModes(shapeMaterial, osg::StateAttribute::ON | osg::StateAttribute::PROTECTED);
        addChild(shapeTransform);
        setShapeColor(shapeColor);

        layout();
        // Rings, knobs, axes and shape are unit geometry scaled to the box: OpenGL scales their normals by the
        // inverse, and unnormalized normals light a ring 7 m in radius with 1/7 of the light (nearly black in
        // vizkit3d, whose fixed lights have little ambient), small knobs too bright
        getOrCreateStateSet()->setMode(GL_NORMALIZE, osg::StateAttribute::ON);
        // it moves itself (receive()), so it needs the events
        setHandleEvents(true);
        // addDragger() does not do this: the parts send their commands to their parent dragger
        setParentDragger(getParentDragger());
    }

    BoxSelectionDragger::~BoxSelectionDragger()
    {
    }

    void BoxSelectionDragger::setupDefaultGeometry()
    {
        for (unsigned int f = 0; f < faces.size(); ++f)
        {
            faces[f]->setupDefaultGeometry();
            handles[f]->setupDefaultGeometry();
        }
        for (unsigned int r = 0; r < rings.size(); ++r)
        {
            // like TranslateRotateDragger: RotateCylinderDragger::setupDefaultGeometry() can't set the thickness
            rings[r]->addChild(new RingNode(1.0f, 0.05f, 0.01f));
        }
    }

    void BoxSelectionDragger::setBox(const osg::Vec3d& center, const osg::Quat& orientation, const osg::Vec3d& newSize)
    {
        for (int i = 0; i < 3; ++i)
        {
            size[i] = std::max(std::abs(newSize[i]), minimumSize);
        }
        size = fittingSize(size);
        setMatrix(osg::Matrixd::rotate(orientation) * osg::Matrixd::translate(center));
        layout();
    }

    osg::Vec3d BoxSelectionDragger::fittingSize(const osg::Vec3d& boxSize) const
    {
        if (selectionShape != SPHERE)
        {
            return boxSize;
        }
        // the sphere fills only a cube: the one of its diameter, the shortest edge
        const double edge = std::min(boxSize.x(), std::min(boxSize.y(), boxSize.z()));
        return osg::Vec3d(edge, edge, edge);
    }

    bool BoxSelectionDragger::turnChangesSelection(const int& axis) const
    {
        // round about the axis: the cross-section of the box across it is a square
        const double a = size[(axis + 1) % 3];
        const double b = size[(axis + 2) % 3];
        const bool round = std::abs(a - b) <= 1e-9 * std::max(a, b);
        switch (selectionShape)
        {
            case BOX:
                return true;
            case SPHERE:
                return false;
            case ELLIPSOID:
                return !round;
            case CYLINDER:
            case CAPSULE:
            case CONE:
                return axis != 2 || !round;
        }
        return true;
    }

    osg::Vec3d BoxSelectionDragger::getCenter() const
    {
        return getMatrix().getTrans();
    }

    osg::Quat BoxSelectionDragger::getOrientation() const
    {
        return getMatrix().getRotate();
    }

    void BoxSelectionDragger::setMinimumSize(const double& value)
    {
        minimumSize = std::max(value, 0.0);
        setBox(getCenter(), getOrientation(), size);
    }

    void BoxSelectionDragger::layout()
    {
        const double mean = (size.x() + size.y() + size.z()) / 3.0;
        // knob edge: large enough to grab, small against the box
        const double knob = 0.08 * mean;

        for (int f = 0; f < 6; ++f)
        {
            const int a = faceAxis(f);
            osg::Vec3d faceCenter;
            faceCenter[a] = faceSign(f) * size[a] / 2.0;
            const osg::Vec2d extent = faceExtent(f, size);
            const osg::Matrixd rotation = faceRotation(f);

            // the default plane spans -0.5..0.5 in x and z
            faces[f]->setMatrix(osg::Matrixd::scale(extent.x(), 1.0, extent.y()) * rotation * osg::Matrixd::translate(faceCenter));
            handles[f]->setMatrix(osg::Matrixd::scale(knob, knob, knob) * rotation * osg::Matrixd::translate(faceCenter));
        }

        // each ring (radius 1 around its z axis) just around the face it turns in: uniform scale only,
        // a non-uniform one would turn the rotations into shears
        const osg::Quat toAxis[3] = {osg::Quat(osg::PI_2, osg::Vec3d(0.0, 1.0, 0.0)),    // z -> x
                                     osg::Quat(-osg::PI_2, osg::Vec3d(1.0, 0.0, 0.0)),   // z -> y
                                     osg::Quat()};
        for (int r = 0; r < 3; ++r)
        {
            const double a = size[(r + 1) % 3];
            const double b = size[(r + 2) % 3];
            const double radius = 0.55 * std::sqrt(a * a + b * b);
            rings[r]->setMatrix(osg::Matrixd::scale(radius, radius, radius) * osg::Matrixd::rotate(toAxis[r]));
            // hidden (neither drawn nor picked) where turning would not change the selected region
            rings[r]->setNodeMask(turnChangesSelection(r) ? ~0u : 0u);
        }

        const double axesLength = 0.25 * mean;
        axes->setMatrix(osg::Matrixd::scale(axesLength, axesLength, axesLength));

        updateShape();
    }

    void BoxSelectionDragger::setSelectionShape(const SelectionShape& shape)
    {
        selectionShape = shape;
        // a sphere shrinks the box to its cube around the same center
        size = fittingSize(size);
        layout();
    }

    void BoxSelectionDragger::setShapeColor(const osg::Vec4& color)
    {
        shapeColor = color;
        const osg::Vec4 ambient(color.r() * 0.6f, color.g() * 0.6f, color.b() * 0.6f, color.a());
        shapeMaterial->setAmbient(osg::Material::FRONT_AND_BACK, ambient);
        // the diffuse alpha is the alpha of the lit surface
        shapeMaterial->setDiffuse(osg::Material::FRONT_AND_BACK, color);
        shapeMaterial->setSpecular(osg::Material::FRONT_AND_BACK, osg::Vec4(0.0f, 0.0f, 0.0f, color.a()));
    }

    void BoxSelectionDragger::setShapeTransparency(const double& transparency)
    {
        osg::Vec4 color = shapeColor;
        color.a() = 1.0f - static_cast<float>(std::min(std::max(transparency, 0.0), 1.0));
        setShapeColor(color);
    }

    void BoxSelectionDragger::updateShape()
    {
        if (selectionShape == BOX)
        {
            shapeTransform->setNodeMask(0);
            return;
        }
        shapeTransform->setNodeMask(~0u);

        // a unit shape (in -0.5..0.5) scaled to the box
        osg::Vec3d scale = size;
        const double length = capsuleLength(size);
        if (selectionShape == SPHERE)
        {
            const double diameter = std::min(size.x(), std::min(size.y(), size.z()));
            scale.set(diameter, diameter, diameter);
        }
        else if (selectionShape == CAPSULE)
        {
            scale.z() = 2.0 * capsuleEndDepth(size);
        }
        shapeTransform->setMatrix(osg::Matrixd::scale(scale));

        // the capsule's middle part depends on the proportions of the box, the other shapes only on their kind
        if (builtShape == selectionShape && shapeGeode->getNumDrawables() > 0 &&
            (selectionShape != CAPSULE || std::abs(length - builtCapsuleLength) < 1e-9))
        {
            return;
        }
        osg::ref_ptr<osg::Shape> unit;
        switch (selectionShape)
        {
            case SPHERE:
            case ELLIPSOID:
                unit = new osg::Sphere(osg::Vec3(), 0.5f);
                break;
            case CYLINDER:
                unit = new osg::Cylinder(osg::Vec3(), 0.5f, 1.0f);
                break;
            case CAPSULE:
                // the end depth becomes 2 * end depth / 2 by the scale above, the middle part size z - 2 * end depth
                unit = new osg::Capsule(osg::Vec3(), 0.5f, static_cast<float>(length));
                break;
            case CONE:
                // osg::Cone's center is a quarter of the height above its base
                unit = new osg::Cone(osg::Vec3(0.0f, 0.0f, -0.25f), 0.5f, 1.0f);
                break;
            default:
                return;
        }
        osg::ref_ptr<osg::TessellationHints> hints = new osg::TessellationHints();
        hints->setDetailRatio(2.0f);
        shapeGeode->removeDrawables(0, shapeGeode->getNumDrawables());
        shapeGeode->addDrawable(new osg::ShapeDrawable(unit, hints));
        builtShape = selectionShape;
        builtCapsuleLength = length;
    }

    bool BoxSelectionDragger::contains(const osg::Vec3d& point) const
    {
        return containsInBox(selectionShape, size, point * osg::Matrixd::inverse(getMatrix()));
    }

    bool BoxSelectionDragger::containsInBox(const SelectionShape& shape, const osg::Vec3d& size, const osg::Vec3d& p)
    {
        // everything lies within the box
        const osg::Vec3d h = size / 2.0;
        if (std::abs(p.x()) > h.x() || std::abs(p.y()) > h.y() || std::abs(p.z()) > h.z())
        {
            return false;
        }
        // relative to the half edges: -1..1 in the box
        const double qx = p.x() / h.x(), qy = p.y() / h.y(), qz = p.z() / h.z();
        const double radial = qx * qx + qy * qy;
        switch (shape)
        {
            case BOX:
                return true;
            case SPHERE:
            {
                const double radius = std::min(h.x(), std::min(h.y(), h.z()));
                return p.length2() <= radius * radius;
            }
            case ELLIPSOID:
                return radial + qz * qz <= 1.0;
            case CYLINDER:
                return radial <= 1.0;
            case CAPSULE:
            {
                // half ellipsoids (half edges x, y and the end depth) centered where the middle part ends
                const double depth = capsuleEndDepth(size);
                const double beyond = std::abs(p.z()) - (h.z() - depth);
                if (beyond <= 0.0)
                {
                    return radial <= 1.0;
                }
                return radial + (beyond / depth) * (beyond / depth) <= 1.0;
            }
            case CONE:
            {
                // the cross-section shrinks from the full ellipse at the base (-z) to the apex (+z)
                const double fromApex = (h.z() - p.z()) / size.z();
                return radial <= fromApex * fromApex;
            }
        }
        return false;
    }

    bool BoxSelectionDragger::isSameBox(const osg::Matrixd& pose, const osg::Vec3d& otherSize) const
    {
        const osg::Matrixd& current = getMatrix();
        const double scale = 1.0 + current.getTrans().length() + std::max(size.x(), std::max(size.y(), size.z()));
        const double epsilon = 1e-9 * scale;
        for (int r = 0; r < 4; ++r)
        {
            for (int c = 0; c < 4; ++c)
            {
                if (std::abs(pose(r, c) - current(r, c)) > epsilon)
                {
                    return false;
                }
            }
        }
        return (otherSize - size).length() <= epsilon;
    }

    bool BoxSelectionDragger::handle(const osgGA::GUIEventAdapter& ea, osgGA::GUIActionAdapter& aa)
    {
        if (ea.getEventType() != osgGA::GUIEventAdapter::PUSH)
        {
            return Dragger::handle(ea, aa);
        }

        // Dragger::handle() picks the nearest part. The faces are drawn as outlines but picked as their
        // whole area, so a knob or ring seen through the box would be hidden by the face in front of it:
        // when the box is the nearest object, its nearest knob or ring on the ray is taken first.
        if (ea.getHandled())
        {
            return false;
        }
        osgViewer::View* view = dynamic_cast<osgViewer::View*>(&aa);
        if (!view)
        {
            return false;
        }
        osgUtil::LineSegmentIntersector::Intersections intersections;
        _pointer.reset();
        if (!view->computeIntersections(ea, intersections, getIntersectionMask()))
        {
            return false;
        }
        auto inPath = [](const osg::NodePath& path, const osg::Node* node) {
            return std::find(path.begin(), path.end(), node) != path.end();
        };
        // the shape inside the box is only shown: not picked, it would hide the far faces, knobs and rings
        for (auto hit = intersections.begin(); hit != intersections.end();)
        {
            hit = inPath(hit->nodePath, shapeTransform.get()) ? intersections.erase(hit) : std::next(hit);
        }
        if (intersections.empty())
        {
            return false;
        }
        auto isKnobOrRing = [&](const osg::NodePath& path) {
            for (const osg::ref_ptr<ResizeHandle>& handle : handles)
            {
                if (inPath(path, handle.get())) return true;
            }
            for (const osg::ref_ptr<RotateCylinderDragger>& ring : rings)
            {
                if (inPath(path, ring.get())) return true;
            }
            return false;
        };
        auto preferred = intersections.end();
        if (inPath(intersections.begin()->nodePath, this))
        {
            for (auto hit = intersections.begin(); hit != intersections.end(); ++hit)
            {
                if (isKnobOrRing(hit->nodePath))
                {
                    preferred = hit;
                    break;
                }
            }
        }
        if (preferred != intersections.end())
        {
            _pointer.addIntersection(preferred->nodePath, preferred->getLocalIntersectPoint());
        }
        for (auto hit = intersections.begin(); hit != intersections.end(); ++hit)
        {
            if (hit != preferred)
            {
                _pointer.addIntersection(hit->nodePath, hit->getLocalIntersectPoint());
            }
        }

        const osg::NodePath& front = _pointer._hitList.front().first;
        if (!inPath(front, this))
        {
            return false;
        }
        // the rest as in Dragger::handle()
        osg::Camera* rootCamera = view->getCamera();
        for (osg::NodePath::const_reverse_iterator ritr = front.rbegin(); ritr != front.rend(); ++ritr)
        {
            osg::Camera* camera = (*ritr)->asCamera();
            if (camera && (camera->getReferenceFrame() != osg::Transform::RELATIVE_RF || camera->getParents().empty()))
            {
                rootCamera = camera;
                break;
            }
        }
        _pointer.setCamera(rootCamera);
        _pointer.setMousePosition(ea.getX(), ea.getY());
        if (handle(_pointer, ea, aa))
        {
            setDraggerActive(true);
            return true;
        }
        return false;
    }

    bool BoxSelectionDragger::handle(const PointerInfo& pi, const osgGA::GUIEventAdapter& ea, osgGA::GUIActionAdapter& aa)
    {
        if (ea.getEventType() == osgGA::GUIEventAdapter::PUSH)
        {
            // a knob sets it again when it is the part pressed
            activeFace = -1;
        }
        return CompositeDragger::handle(pi, ea, aa);
    }

    bool BoxSelectionDragger::receive(const MotionCommand& command)
    {
        switch (command.getStage())
        {
            case MotionCommand::START:
            {
                startPose = getMatrix();
                startSize = size;
                osg::NodePath nodePathToRoot;
                computeNodePathToRoot(*this, nodePathToRoot);
                startLocalToWorld = osg::computeLocalToWorld(nodePathToRoot);
                startWorldToLocal = osg::Matrixd::inverse(startLocalToWorld);
                dragging = true;
                moved = false;
                return true;
            }
            case MotionCommand::MOVE:
            {
                if (!dragging)
                {
                    return false;
                }
                // the motion in the coordinates of the box when the drag started (as osgManipulator's
                // DraggerTransformCallback does it); the parts keep their start pose for the whole drag
                const osg::Matrixd motion = startLocalToWorld * command.getWorldToLocal() * command.getMotionMatrix()
                                          * command.getLocalToWorld() * startWorldToLocal;
                // no motion (yet, or back where it started): exactly the start, not that up to rounding
                osg::Matrixd newPose = startPose;
                osg::Vec3d newSize = startSize;
                if (command.getMotionMatrix().isIdentity())
                {
                }
                else if (activeFace >= 0)
                {
                    // the knob's face moves by the motion along its normal, the opposite face stays
                    const int a = faceAxis(activeFace);
                    const double s = faceSign(activeFace);
                    newSize[a] = std::max(startSize[a] + s * motion.getTrans()[a], minimumSize);
                    osg::Vec3d shift;
                    shift[a] = s * (newSize[a] - startSize[a]) / 2.0;
                    newPose = osg::Matrixd::translate(shift) * startPose;
                    if (selectionShape == SPHERE)
                    {
                        // the cube stays a cube: the other edges grow alike, evenly about the center
                        newSize.set(newSize[a], newSize[a], newSize[a]);
                    }
                }
                else
                {
                    // moved or turned: keep the pose rigid against rounding
                    const osg::Matrixd pose = motion * startPose;
                    newPose = osg::Matrixd::rotate(pose.getRotate()) * osg::Matrixd::translate(pose.getTrans());
                }
                // a drag that does not move the mouse (or not yet) changes and reports nothing; the rings'
                // projector returns a rotation of ~1e-15 then
                if (isSameBox(newPose, newSize))
                {
                    return true;
                }
                setMatrix(newPose);
                size = newSize;
                layout();
                moved = true;
                boxChanged(*this, false);
                return true;
            }
            case MotionCommand::FINISH:
            {
                if (!dragging)
                {
                    return false;
                }
                // still dragging while the final box is reported: a listener that writes the box elsewhere
                // and gets it back (setBox()) would otherwise set it from half of its own update
                if (moved)
                {
                    boxChanged(*this, true);
                }
                dragging = false;
                activeFace = -1;
                return true;
            }
            default:
                return false;
        }
    }

}//end namespace
