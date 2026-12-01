/*
 * This file is part of the VERNIER Library.
 *
 * Copyright (c) 2018-2026 CNRS, ENSMM, UMLP.
 */

/** \file VernierMatlab.cpp
 *
 *  Implementation of the Matlab interface declared in VernierMatlab.hpp: each
 *  method converts its arguments and forwards to the C++ detector. Exceptions
 *  go through, Matlab turns them into errors.
 */

#include "VernierMatlab.hpp"
#include "Vernier.hpp"

#include <map>
#include <stdexcept>

namespace {

    Pose fromVernier(const vernier::Pose & pose) {
        Pose result(pose.x, pose.y, pose.z, pose.alpha, pose.beta, pose.gamma, pose.pixelSize);
        result.is3D = pose.is3D;
        return result;
    }

    vernier::Pose toVernier(const Pose & pose) {
        vernier::Pose result(pose.x, pose.y, pose.z, pose.alpha, pose.beta, pose.gamma, pose.pixelSize);
        result.is3D = pose.is3D;
        return result;
    }

    std::vector<double> flatten(const Eigen::Matrix4d & matrix) {
        return std::vector<double>(matrix.data(), matrix.data() + 16);
    }

    vernier::Backend toVernier(Backend backend) {
        return backend == Backend::CUDA ? vernier::Backend::CUDA : vernier::Backend::CPU;
    }

    Backend fromVernier(vernier::Backend backend) {
        return backend == vernier::Backend::CUDA ? Backend::CUDA : Backend::CPU;
    }

    /** The markers of a stamp or HP code detector, the two kinds that have some. */
    const std::map<int, vernier::Pose> & markersOf(vernier::PatternDetector & detector) {
        if (vernier::StampPatternDetector * stamp = dynamic_cast<vernier::StampPatternDetector *> (&detector)) {
            return stamp->markers;
        }
        if (vernier::HPCodePatternDetector * code = dynamic_cast<vernier::HPCodePatternDetector *> (&detector)) {
            return code->markers;
        }
        throw std::invalid_argument("only stamp and HP code detectors have markers.");
    }

    /** Gives the free factories access to the protected constructor. */
    struct Wrapped : PeriodicPatternDetector {
        explicit Wrapped(std::unique_ptr<vernier::PatternDetector> created) {
            detector = std::move(created);
        }
    };
}

/* ─── Pose ────────────────────────────────────────────────────────────────── */

Pose::Pose() {
}

Pose::Pose(double x, double y, double alpha, double pixelSize)
: x(x), y(y), alpha(alpha), pixelSize(pixelSize) {
}

Pose::Pose(double x, double y, double z, double alpha, double beta, double gamma, double pixelSize)
: x(x), y(y), z(z), alpha(alpha), beta(beta), gamma(gamma), pixelSize(pixelSize), is3D(true) {
}

std::string Pose::toString() const {
    return toVernier(*this).toString();
}

std::vector<double> Pose::getCameraToPatternTransformationMatrix() const {
    return flatten(toVernier(*this).getCameraToPatternTransformationMatrix());
}

std::vector<double> Pose::getPatternToCameraTransformationMatrix() const {
    return flatten(toVernier(*this).getPatternToCameraTransformationMatrix());
}

/* ─── PatternDetector ─────────────────────────────────────────────────────── */

PatternDetector::PatternDetector() {
}

PatternDetector::~PatternDetector() {
}

void PatternDetector::compute(const std::vector<double> & image, int rows, int cols) {
    if (rows <= 0 || cols <= 0) {
        throw std::invalid_argument("the image must have at least one row and one column.");
    }
    if (image.size() != (size_t) rows * (size_t) cols) {
        throw std::invalid_argument("the image must hold rows * cols values.");
    }
    detector->compute(Eigen::Map<const Eigen::ArrayXXd>(image.data(), rows, cols));
}

bool PatternDetector::patternFound() {
    return detector->patternFound();
}

bool PatternDetector::patternFound(int id) {
    return detector->patternFound(id);
}

int PatternDetector::patternCount() {
    return detector->patternCount();
}

Pose PatternDetector::get2DPose() {
    return fromVernier(detector->get2DPose());
}

Pose PatternDetector::get2DPose(int id) {
    return fromVernier(detector->get2DPose(id));
}

Pose PatternDetector::get3DPose() {
    return fromVernier(detector->get3DPose());
}

Pose PatternDetector::get3DPose(int id) {
    return fromVernier(detector->get3DPose(id));
}

std::vector<Pose> PatternDetector::getAll3DPoses() {
    return getAll3DPoses(-1);
}

std::vector<Pose> PatternDetector::getAll3DPoses(int id) {
    std::vector<Pose> result;
    for (const vernier::Pose & pose : detector->getAll3DPoses(id)) {
        result.push_back(fromVernier(pose));
    }
    return result;
}

std::vector<int> PatternDetector::getMarkerIds() {
    std::vector<int> ids;
    for (const auto & marker : markersOf(*detector)) {
        ids.push_back(marker.first);
    }
    return ids;
}

void PatternDetector::setBackend(Backend backend) {
    detector->setBackend(toVernier(backend));
}

Backend PatternDetector::getBackend() {
    return fromVernier(detector->getBackend());
}

std::string PatternDetector::getClassname() {
    return detector->getClassname();
}

std::string PatternDetector::toString() {
    return detector->toString();
}

std::string PatternDetector::getDescription() {
    return detector->getDescription();
}

std::string PatternDetector::getAuthor() {
    return detector->getAuthor();
}

std::string PatternDetector::getDate() {
    return detector->getDate();
}

std::string PatternDetector::getUnit() {
    return detector->getUnit();
}

/* ─── PeriodicPatternDetector ─────────────────────────────────────────────── */

namespace {

    vernier::PeriodicPatternDetector & periodic(vernier::PatternDetector & detector) {
        vernier::PeriodicPatternDetector * result = dynamic_cast<vernier::PeriodicPatternDetector *> (&detector);
        if (result == nullptr) {
            throw std::invalid_argument("this method is not available for this kind of detector.");
        }
        return *result;
    }
}

PeriodicPatternDetector::PeriodicPatternDetector() {
}

PeriodicPatternDetector::PeriodicPatternDetector(double physicalPeriod) {
    detector.reset(new vernier::PeriodicPatternDetector(physicalPeriod));
}

Pose PeriodicPatternDetector::get3DPosePerspective(double focalLength) {
    return fromVernier(periodic(*detector).get3DPosePerspective(focalLength));
}

void PeriodicPatternDetector::setPhysicalPeriod(double physicalPeriod) {
    periodic(*detector).setPhysicalPeriod(physicalPeriod);
}

double PeriodicPatternDetector::getPhysicalPeriod() {
    return periodic(*detector).getPhysicalPeriod();
}

void PeriodicPatternDetector::setSigma(double sigma) {
    periodic(*detector).setSigma(sigma);
}

void PeriodicPatternDetector::setCropFactor(double cropFactor) {
    periodic(*detector).setCropFactor(cropFactor);
}

void PeriodicPatternDetector::setMinFrequency(double minFrequency) {
    periodic(*detector).setMinFrequency(minFrequency);
}

void PeriodicPatternDetector::setMaxFrequency(double maxFrequency) {
    periodic(*detector).setMaxFrequency(maxFrequency);
}

void PeriodicPatternDetector::setMinPeakPower(double minPeakPower) {
    periodic(*detector).setMinPeakPower(minPeakPower);
}

void PeriodicPatternDetector::setSmoothingKernelSize(int smoothingKernelSize) {
    periodic(*detector).setSmoothingKernelSize(smoothingKernelSize);
}

/* ─── Other detectors ─────────────────────────────────────────────────────── */

MegarenaPatternDetector::MegarenaPatternDetector(double physicalPeriod, int codeSize) {
    detector.reset(new vernier::MegarenaPatternDetector(physicalPeriod, codeSize));
}

BitmapPatternDetector::BitmapPatternDetector() {
}

BitmapPatternDetector::BitmapPatternDetector(double physicalPeriod, const std::string & filename) {
    detector.reset(new vernier::BitmapPatternDetector(physicalPeriod, filename));
}

StampPatternDetector::StampPatternDetector(double physicalPeriod, const std::string & filename, int snapshotSize) {
    detector.reset(new vernier::StampPatternDetector(physicalPeriod, filename, snapshotSize));
}

void StampPatternDetector::addBitmap(const std::string & filename) {
    dynamic_cast<vernier::StampPatternDetector &> (*detector).addBitmap(filename);
}

HPCodePatternDetector::HPCodePatternDetector(double physicalPeriod, int numberHalfPeriods, int snapshotSize) {
    detector.reset(new vernier::HPCodePatternDetector(physicalPeriod, numberHalfPeriods, snapshotSize));
}

/* ─── Factories and library ───────────────────────────────────────────────── */

PeriodicPatternDetector newDetector(const std::string & classname) {
    return newDetector(classname, Backend::CPU);
}

PeriodicPatternDetector newDetector(const std::string & classname, Backend backend) {
    return Wrapped(vernier::Detector::newInstance(classname, toVernier(backend)));
}

PeriodicPatternDetector loadDetector(const std::string & filename) {
    return loadDetector(filename, Backend::CPU);
}

PeriodicPatternDetector loadDetector(const std::string & filename, Backend backend) {
    return Wrapped(vernier::Detector::loadFromJSON(filename, toVernier(backend)));
}

bool cudaAvailable() {
    return vernier::cudaAvailable();
}

std::string version() {
    return VERNIER_VERSION;
}
