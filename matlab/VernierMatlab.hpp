/*
 * This file is part of the VERNIER Library.
 *
 * Copyright (c) 2018-2026 CNRS, ENSMM, UMLP.
 */

/** \file VernierMatlab.hpp
 *
 *  Interface of the VERNIER library for Matlab.
 *
 *  Matlab generates its bindings from this header with clibgen (see
 *  build_interface.m), so it only uses the types clibgen understands:
 *  fundamental types, std::string, std::vector and the classes declared here.
 *  The classes forward to the C++ detectors, which stay hidden behind a pointer,
 *  so that neither OpenCV nor Eigen appear in the interface.
 *
 *  Images are vectors of rows * cols doubles in [0, 1], stored column by column
 *  as Matlab stores its matrices: pass image(:) along with size(image).
 */

#ifndef VERNIER_MATLAB_HPP
#define VERNIER_MATLAB_HPP

#include <memory>
#include <string>
#include <vector>

#if defined(_WIN32)
#  if defined(VERNIER_MATLAB_BUILD)
#    define VERNIER_MATLAB_API __declspec(dllexport)
#  else
#    define VERNIER_MATLAB_API __declspec(dllimport)
#  endif
#elif defined(__GNUC__) && defined(VERNIER_MATLAB_BUILD)
#  define VERNIER_MATLAB_API __attribute__((visibility("default")))
#else
#  define VERNIER_MATLAB_API
#endif

namespace vernier {
    class PatternDetector;
}

/** Compute backend of the phase computation. CUDA needs a library built with
 * -DUSE_CUDA=ON and a CUDA device, see cudaAvailable(). */
enum class Backend {
    CPU,
    CUDA
};

/** Pose of a pattern: translations x, y, z (in the unit of the period of the
 * pattern) and intrinsic rotations alpha about Z, beta about Y and gamma about
 * X (in radians). is3D is false when the pose only defines x, y and alpha. */
class VERNIER_MATLAB_API Pose {
public:
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double alpha = 0.0;
    double beta = 0.0;
    double gamma = 0.0;
    double pixelSize = 1.0;
    bool is3D = false;

    Pose();
    Pose(double x, double y, double alpha, double pixelSize);
    Pose(double x, double y, double z, double alpha, double beta, double gamma, double pixelSize);

    std::string toString() const;

    /** 4x4 matrix transforming a point from the pattern frame to the camera
     * frame, as 16 values column by column: reshape(m, 4, 4) in Matlab. */
    std::vector<double> getCameraToPatternTransformationMatrix() const;

    /** 4x4 matrix transforming a point from the camera frame to the pattern
     * frame, as 16 values column by column. */
    std::vector<double> getPatternToCameraTransformationMatrix() const;
};

/** Base class of the detectors. */
class VERNIER_MATLAB_API PatternDetector {
public:
    virtual ~PatternDetector();

    /** Detects the patterns in an image of rows * cols doubles in [0, 1],
     * stored column by column, and estimates their poses. */
    void compute(const std::vector<double> & image, int rows, int cols);

    /** True if patterns have been detected and localized. */
    bool patternFound();
    /** True if the pattern (or marker) of the given id has been localized. */
    bool patternFound(int id);

    /** Number of detected patterns. */
    int patternCount();

    /** 2D pose (x, y, alpha) of the first pattern. */
    Pose get2DPose();
    Pose get2DPose(int id);

    /** Most likely 3D pose of the first pattern. */
    Pose get3DPose();
    Pose get3DPose(int id);

    /** Possible 3D poses of the first pattern in case of ambiguities. */
    std::vector<Pose> getAll3DPoses();
    std::vector<Pose> getAll3DPoses(int id);

    /** Ids of the markers found by a stamp or HP code detector, in increasing
     * order, to be passed to patternFound(id) and get2DPose(id). */
    std::vector<int> getMarkerIds();

    void setBackend(Backend backend);
    Backend getBackend();

    std::string getClassname();
    std::string toString();
    std::string getDescription();
    std::string getAuthor();
    std::string getDate();
    std::string getUnit();

protected:
    std::shared_ptr<vernier::PatternDetector> detector;
    PatternDetector();
};

/** Detector of periodic patterns, the base of all the other detectors. */
class VERNIER_MATLAB_API PeriodicPatternDetector : public PatternDetector {
public:
    explicit PeriodicPatternDetector(double physicalPeriod);

    /** 3D pose assuming a perspective projection of the given focal length (in pixels). */
    Pose get3DPosePerspective(double focalLength);

    void setPhysicalPeriod(double physicalPeriod);
    double getPhysicalPeriod();
    void setSigma(double sigma);
    void setCropFactor(double cropFactor);
    void setMinFrequency(double minFrequency);
    void setMaxFrequency(double maxFrequency);
    void setMinPeakPower(double minPeakPower);
    void setSmoothingKernelSize(int smoothingKernelSize);

protected:
    PeriodicPatternDetector();
};

/** Detector of megarena patterns, periodic patterns with an embedded binary
 * code of codeSize bits giving the absolute position. */
class VERNIER_MATLAB_API MegarenaPatternDetector : public PeriodicPatternDetector {
public:
    MegarenaPatternDetector(double physicalPeriod, int codeSize);
};

/** Detector of bitmap patterns, periodic patterns whose dots follow a bitmap
 * read from a PNG file (white dots on a black background). */
class VERNIER_MATLAB_API BitmapPatternDetector : public PeriodicPatternDetector {
public:
    BitmapPatternDetector(double physicalPeriod, const std::string & filename);

protected:
    BitmapPatternDetector();
};

/** Detector of stamps, small square bitmap markers. The bitmap must be square
 * with an odd number of dots, and snapshotSize is the largest diagonal of a
 * stamp in the image, in pixels. */
class VERNIER_MATLAB_API StampPatternDetector : public BitmapPatternDetector {
public:
    StampPatternDetector(double physicalPeriod, const std::string & filename, int snapshotSize);

    /** Adds a stamp bitmap of the same size as the first one, so that several
     * kinds of stamps are recognised. */
    void addBitmap(const std::string & filename);
};

/** Detector of HP codes, periodic QR-like markers. numberHalfPeriods is the
 * size of the code in half periods along one direction (4k + 1, e.g. 33 or
 * 37) and snapshotSize the largest size of a code in the image, in pixels. */
class VERNIER_MATLAB_API HPCodePatternDetector : public PeriodicPatternDetector {
public:
    HPCodePatternDetector(double physicalPeriod, int numberHalfPeriods, int snapshotSize);
};

/** Creates a detector with default parameters from its class name:
 * "PeriodicPattern", "MegarenaPattern", "BitmapPattern", "HPCodePattern" or
 * "StampPattern". */
VERNIER_MATLAB_API PeriodicPatternDetector newDetector(const std::string & classname);
VERNIER_MATLAB_API PeriodicPatternDetector newDetector(const std::string & classname, Backend backend);

/** Creates the detector described by a JSON pattern file. */
VERNIER_MATLAB_API PeriodicPatternDetector loadDetector(const std::string & filename);
VERNIER_MATLAB_API PeriodicPatternDetector loadDetector(const std::string & filename, Backend backend);

/** True if the library was built with CUDA support and a device is present. */
VERNIER_MATLAB_API bool cudaAvailable();

/** Version of the library, e.g. "1.2". */
VERNIER_MATLAB_API std::string version();

#endif
