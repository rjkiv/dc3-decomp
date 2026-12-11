#pragma once
#include "obj/Data.h"
#include "obj/Object.h"
#include "rndobj/Highlight.h"
#include "rndobj/Trans.h"
#include "math/Geo.h"
#include "math/Mtx.h"
#include "math/Sphere.h"
#include "utl/MemMgr.h"

class RndCam;

enum HighlightStyle {
    kHighlightWireframe = 0x0000,
    kHighlightSphere = 0x0001,
    kHighlightNone = 0x0002,
    kHighlightWireframeWithNormals = 0x0003,
    kNumHighlightStyles = 0x0004,
};

/**
 * @brief An object that is drawable.
 * Original _objects description:
 * "Base class for drawable objects. Draw objects either
 * render polys or determine rendering state."
 */
class RndDrawable : public virtual RndHighlightable {
public:
    struct Collision {
        Collision() {}
        Collision(RndDrawable *o, float d, const Plane &p)
            : object(o), distance(d), plane(p) {}
        RndDrawable *object; // offset 0x0, size 0x4
        float distance; // offset 0x4, size 0x4
        Plane plane; // offset 0x10, size 0x10
    };

    OBJ_CLASSNAME(Draw);
    OBJ_SET_TYPE(Draw);
    virtual DataNode Handle(DataArray *, bool);
    virtual bool SyncProperty(DataNode &, DataArray *, int, PropOp);
    virtual void Save(BinStream &);
    virtual void Copy(const Hmx::Object *, Hmx::Object::CopyType);
    virtual void Load(BinStream &);
    /** "Calculates the bounding sphere for the object." */
    virtual void UpdateSphere() { mSphere.Zero(); }
    virtual float GetDistanceToPlane(const Plane &plane, Vector3 &v) { return 0; }
    virtual bool MakeWorldSphere(Sphere &s, bool calc) { return false; }
    /** Get the current camera to use. */
    virtual RndCam *CamOverride() { return nullptr; }
    virtual void Mats(std::list<class RndMat *> &mats, bool allocTempMats) {}
    virtual void Draw();
    virtual void DrawShowing() {}
    virtual void DrawShadow(const Transform &light, float zOffset) {}
    /** Get the list of this Object's children that are drawable. */
    virtual void ListDrawChildren(std::list<RndDrawable *> &) {}
    virtual RndDrawable *CollideShowing(const Segment &s, float &dist, Plane &plane) {
        return nullptr;
    }
    virtual int CollidePlane(const Plane &plane);
    virtual void CollideList(const Segment &s, std::list<Collision> &collisions);
    virtual void DrawPreClear() {}
    virtual void UpdatePreClearState() {}
    virtual void Highlight();

    OBJ_MEM_OVERLOAD(0x25);
    NEW_OBJ(RndDrawable);
    REGISTER_OBJ(RndDrawable)

    void SetShowing(bool);
    bool Showing() const { return mShowing; }
    void SetDrawOrder(float order) { mOrder = order; }
    float DrawOrder() const { return mOrder; }
    RndDrawable *Collide(const Segment &, float &, Plane &);
    bool CollideSphere(const Segment &);
    void SetSphere(const Sphere &s) { mSphere = s; }
    const Sphere &GetSphere() const { return mSphere; }

    static void DumpLoad(BinStream &bs);
    static HighlightStyle GetHighlightStyle() { return sHighlightStyle; }
    static void SetHighlightStyle(HighlightStyle hs) { sHighlightStyle = hs; }
    static float GetNormalDisplayLength() { return sNormalDisplayLength; }
    static void SetNormalDisplayLength(float f) { sNormalDisplayLength = f; }
    static bool GetForceSubpartSelection() { return sForceSubpartSelection; }
    static void SetForceSubpartSelection(bool b) { sForceSubpartSelection = b; }

protected:
    RndDrawable();

    static HighlightStyle sHighlightStyle;
    static float sNormalDisplayLength;
    static bool sForceSubpartSelection;

    /** Handler to copy another RndDrawable's sphere to this one's.
     * @param [in] arr The supplied DataArray.
     * Expected DataArray contents:
     *     Node 2: the other RndDrawable.
     * Example usage: {$this copy_sphere other_obj}
     */
    DataNode OnCopySphere(const DataArray *arr);
    /** Handler to retrieve this RndDrawable's sphere properties.
     * @param [in] arr The supplied DataArray.
     * Expected DataArray contents:
     *     Nodes 2-5: vars to house this sphere's center X/Y/Z coordinates and radius.
     * Example usage: {$this get_sphere $x $y $z $radius}
     */
    DataNode OnGetSphere(const DataArray *arr);
    /** Handler to set whether or not this RndDrawable is showing.
     * @param [in] arr The supplied DataArray.
     * Expected DataArray contents:
     *     Node 2: a boolean for showing or hiding.
     * Example usage: {$this set_showing TRUE}
     */
    DataNode OnSetShowing(const DataArray *arr);
    /** Handler to get whether or not this RndDrawable is showing.
     * @returns True if showing, false if not.
     * Example usage: {$this showing}
     */
    DataNode OnShowing(const DataArray *);
    /** Handler to zero this RndDrawable's sphere.
     * Example usage: {$this zero_sphere}
     */
    DataNode OnZeroSphere(const DataArray *);
    DataNode OnGetDrawChildren(const DataArray *);

    /** "Whether the object and its Draw children are drawn or collided with." */
    bool mShowing; // 0x8
    /** "bounding sphere" */
    Sphere mSphere; // 0xc
    /** "Draw order within proxies, lower numbers are drawn first,
        so assign numbers from the outside-in (unless translucent), to minimize overdraw.
        In groups, draw_order will be ignored unless you explicitly
        click the sort button."*/
    float mOrder; // 0x20
    /** "List of up to 6 transformable objects which specify user-defined clip planes
        (for a given trans, the plane will run through the trans position,
        and use the rotated z-axis for the plane normal)." */
    ObjPtrVec<RndTransformable> mClipPlanes; // 0x24
};

class DrawPtrVec : public ObjPtrVec<RndDrawable> {
public:
    DrawPtrVec(Hmx::Object *owner) : ObjPtrVec<RndDrawable>(owner) {}

    void Draw() const {
        FOREACH (it, *this) {
            (*it)->Draw();
        }
    }

    void PushBack(std::list<RndDrawable *> &) const;

    RndDrawable *CollideShowing(const Segment &s, float &f, Plane &pl) const {
        Vector3 v70;
        RndDrawable *ret = nullptr;
        Segment mySegment = s;
        f = 1;
        for (auto it = begin(); it != end(); ++it) {
            RndDrawable *cur = (*it)->Collide(mySegment, v70.x, pl);
            if (cur) {
                ret = cur;
                float oldX = v70.x;
                Interp(mySegment.start, mySegment.end, v70.x, mySegment.end);
                f *= oldX;
            }
        }
        return ret;
    }

    void CollideList(const Segment &s, std::list<RndDrawable::Collision> &c) const {
        FOREACH (it, *this) {
            (*it)->CollideList(s, c);
        }
    }
};
